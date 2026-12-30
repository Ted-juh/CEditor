<script>
  import BackgroundRenderer from '../../CE_Panel/components/BackgroundRenderer.svelte';
  import PatternLayers from '../../CE_Panel/components/PatternLayers.svelte';
  import { hasPatterns } from '../utils/patternLayers.js';
  import CanvasControlSelectionOverlay from './CanvasControlSelectionOverlay.svelte';
  import CanvasControlNested from './CanvasControl.svelte';
  import { getChildControls, computeFlowLayout, controlPanelRect, panelToLocalPoint, selectionRoots, collectSubtreeIds, findControlById, buildControlIndex, getAncestorIds, flatControlsWithPanelRects } from '../utils/containment.js';
  import { containerDropTargetId } from '../stores/containerDrag.js';
  import { sortControlsForRender } from '../utils/controlOrder.js';
  import { anchoredPositions, axisIsDerived, fitSettings, fitsAnyAxis, fittedSizeDeep } from '../utils/containerFit.js';
  import { plainFillCSS, fillShapeCSS } from '../utils/plainFillCSS.js';
  import { shadowCastShape } from '../utils/shadowCast.js';
  import { joystickSilhouette } from '../utils/joystickLayout.js';
  import { observeElementMetrics } from '../utils/batchedElementMetrics.js';
  import InteractivePartRenderer from './InteractivePartRenderer.svelte';
  import { drawnPartEntries } from '../utils/booleanGroups.js';
  import { bakeStaticPartEntries } from '../utils/staticPartBaking.js';
  import SliderFamilyRenderer from './SliderFamilyRenderer.svelte';
  import { SLIDER_SEMANTIC_PARTS, hasSliderControlParts } from '../utils/sliderControlPart.js';
  import ControlAnatomy from './ControlAnatomy.svelte';
  import { anatomyForm } from '../models/controlAnatomy.js';
  import { BUTTON_DEVICE_TYPES, buttonDeviceDrawn, isButtonDevicePart } from '../models/buttonDeviceParts.js';
  import { METER_DEVICE_TYPES, meterDeviceDrawn, isMeterDevicePart } from '../models/meterDeviceParts.js';
  import { meterLevelSignals } from '../utils/meterLayout.js';
  import { effectNeedleStep, meterBallistics } from '../utils/meterMotion.js';
  import { CROSSFADER_DEVICE_TYPES, isCrossfaderDevicePart } from '../models/crossfaderDeviceParts.js';
  import { RIBBON_DEVICE_TYPES, isRibbonDevicePart } from '../models/ribbonDeviceParts.js';
  import LcdDisplayRenderer from './LcdDisplayRenderer.svelte';
  import ParameterStatusEditor from './ParameterStatusEditor.svelte';
  import { parameterStatusDesignModel } from '../utils/parameterStatus.js';
  import PixelDisplayRenderer from './PixelDisplayRenderer.svelte';
  import ScriptDrawOverlay from './ScriptDrawOverlay.svelte';
  import MeterRenderer from './MeterRenderer.svelte';
  import ShapeRenderer from './ShapeRenderer.svelte';
  import { ownRendererKind } from '../models/componentFamilies.js';
  import KeyboardRenderer from './KeyboardRenderer.svelte';
  import { keyboardKeys } from '../utils/keyboardLayout.js';
  import { chordName, noteLabel } from '../utils/chordNames.js';
  import StepSequencerRenderer from './StepSequencerRenderer.svelte';
  import TabContainerRenderer from './TabContainerRenderer.svelte';
  import MenuBarRenderer from './MenuBarRenderer.svelte';
  import CurveDisplayRenderer from './CurveDisplayRenderer.svelte';
  import { isChildOnActivePage, tabGeometry, tabPages, activePageIndex } from '../utils/tabContainerLayout.js';
  import TabMotion from './TabMotion.svelte';
  import MenuBarMotion from './MenuBarMotion.svelte';
  import { barTitles } from '../utils/menuBarModel.js';
  import { withRowState } from '../utils/menuModel.js';
  import ScrollMotion from './ScrollMotion.svelte';
  import ImageMotion from './ImageMotion.svelte';
  import FrameMotion from './FrameMotion.svelte';
  import { motionDrawn } from '../utils/motionSources.js';
  import ScrollAreaRenderer from './ScrollAreaRenderer.svelte';
  import { clampScroll, scrollGeometry } from '../utils/scrollAreaLayout.js';
  import EnvelopeRenderer from './EnvelopeRenderer.svelte';
  import { resolveLinkedEnvelope } from '../utils/linkedEnvelope.js';
  import MatrixRenderer from './MatrixRenderer.svelte';
  import JoystickRenderer from './JoystickRenderer.svelte';
  import CrossfaderRenderer from './CrossfaderRenderer.svelte';
  import NumpadRenderer from './NumpadRenderer.svelte';
  import RibbonRenderer from './RibbonRenderer.svelte';
  import MacroRenderer from './MacroRenderer.svelte';
  import OrbitRenderer from './OrbitRenderer.svelte';
  import LooperRenderer from './LooperRenderer.svelte';
  import RouterRenderer from './RouterRenderer.svelte';
  import TimbreRenderer from './TimbreRenderer.svelte';
  import TuringRenderer from './TuringRenderer.svelte';
  import KineticRenderer from './KineticRenderer.svelte';
  import ConstellationRenderer from './ConstellationRenderer.svelte';
  import ConstraintRenderer from './ConstraintRenderer.svelte';
  import ChordPadRenderer from './ChordPadRenderer.svelte';
  import ArpRenderer from './ArpRenderer.svelte';
  import NoteRibbonRenderer from './NoteRibbonRenderer.svelte';
  import DrumPadsRenderer from './DrumPadsRenderer.svelte';
  import PanicRenderer from './PanicRenderer.svelte';
  import SplitZoneRenderer from './SplitZoneRenderer.svelte';
  import PhraseRenderer from './PhraseRenderer.svelte';
  import RecorderRenderer from './RecorderRenderer.svelte';
  import HarmoniserRenderer from './HarmoniserRenderer.svelte';
  import SetlistRenderer from './SetlistRenderer.svelte';
  import TransportRenderer from './TransportRenderer.svelte';
  import ListboxRenderer from './ListboxRenderer.svelte';
  import LabelMotion from './LabelMotion.svelte';
  import ComboboxMotion from './ComboboxMotion.svelte';
  import TextInputMotion from './TextInputMotion.svelte';
  import SpinnerMotion from './SpinnerMotion.svelte';
  import { getCurrentRangeValue, getRangeStartValue, getRangeEndValue, getRangeMin, getRangeMax, getRangeStep } from '../utils/rangeBehavior.js';
  import { listboxDefaultSelectedValues } from '../utils/listboxLayout.js';
  import { activePanel, selectedComponentIds, selectComponent, multiDragDelta, keyObjectId, updatePanel } from '../stores/panels.js';
  import { selectionScopeIds } from '../stores/selectionScope.js';
  import SceneryGround from './SceneryGround.svelte';
  import { planSceneryFold, sceneryHoldSet } from '../utils/sceneryModel.js';
  import { foldSceneryInEditor } from '../stores/runtimePreferences.js';
  import { scriptTouchedControlIds } from '../stores/scriptTouchedControls.js';
  import { layerTints } from '../stores/panelLayerActions.js';
  import { normalizeLayerName } from '../utils/panelLayers.js';
  import { applyControlPatchesById, duplicateControlsInPlace, getSection, updateControlProperty, reparentControls } from '../stores/controls.js';
  import { pushSnapshot } from '../stores/history.js';
  import { adoptParameterMetadata } from '../utils/parameterAdoption.js';
  import { storedFonts, storedIcons, fontRuntimeStatus, ensureStoredFontLoaded } from '../stores/appSettings.js';
  import { documentIcons, resolveIcon } from '../utils/documentIcons.js';
  import { iconImageStyle, iconPlacement } from './iconLook.js';
  import { nativeFontPreviews, requestNativeFontPreview } from '../stores/nativeFontPreviews.js';
  import { get } from 'svelte/store';
  import { onDestroy } from 'svelte';
  import { keyframeOverlays } from '../stores/keyframeOverlays.js';
  import { syncKeyframePlayer, disposeKeyframePlayer } from '../utils/keyframePlayer.js';
  import { showDistances } from '../stores/editorView.js';
  import { guides, selectedGuide } from '../stores/guides.js';
  import { fileCache, loadFile } from '../stores/fileCache.js';
  import { findAlignmentSnap, computeDistances, snapMovingRect, snapResizeRect } from '../utils/canvasSnapping.js';
  import { framedGuides, hasSelectedAncestor, multiDragPatches, toPanelDistances, toPanelGuides } from '../utils/canvasDragFrame.js';
  import { attachedFollowers, textShownOwners, withAttached } from '../utils/attachedLabels.js';
  import { setActivePanelSnapGuides, clearActivePanelSnapGuides } from '../stores/panelSnapGuides.js';
  import { blendsThroughControl, buildBlendCSS, buildFilterCSS } from '../utils/effectsCSS.js';
  import { hasBackgroundEffects } from '../utils/surfaceEffects.js';
  import EffectSurface from '../../CE_Panel/components/EffectSurface.svelte';
  import { gradientToCSS } from '../utils/gradientCSS.js';
  import { resolveInteractiveControl, resolveInteractionContext } from '../utils/interactionRuntime.js';
  import { authoredShownText } from '../utils/labelText.js';
  import { createTransitionTracker } from '../utils/transitionSelection.js';
  import { rootTransitionDeclaration, colourTransitionVar, transitionDeclaration } from '../utils/transitionCss.js';
  import { systemReducedMotion } from '../stores/reducedMotion.js';
  import { noteAnimationsFired, animationPlays, requestAnimationPlay } from '../stores/animationActivity.js';
  import { splitText, textEffectSpan, textPieceStyles, reelColumns, REEL_WINDOW, odometerChanged, wordsHistory } from '../utils/textEffects.js';
  import { createKeyframePlayer, animationDeclaration, colourVariables, controlColoursOnBody } from '../utils/keyframeAnimation.js';
  import { bodyPartOf } from '../utils/partsBody.js';
  import { transport } from '../stores/transport.js';
  import {
    getMouseSection,
    resolveCursorCss,
    resolveHitTestClipPath,
    resolveSurfaceTabIndex,
    resolveTabIndex,
    childrenAcceptPointer,
    showsFocusOutline,
    isFocusableFor,
    acceptsPointerFor,
    raisesOnClick,
  } from '../utils/mouseBehavior.js';
  import { visibleChoiceRows, dependsOnId, dependentControl } from '../utils/dependentChoices.js';
  import { flatControls } from '../utils/containment.js';
  import { applyPanelDependentChoices } from '../stores/interactionPreview.js';
  import { measurePerfDebug } from '../utils/perfDebug.js';
  import { segmentEditScope } from '../stores/segmentEditScope.js';
  import { normalizeSegmentTargetIds } from '../utils/segmentTargets.js';
  import { getBindingCompatibility } from '../models/componentPorts.js';
  import { midiControlBindingFrom } from '../utils/midiControlBindings.js';
  import { deviceParameterDrag } from '../stores/deviceParameterDrag.js';
  import { numberOr } from '../utils/primitives.js';
  import { DEFAULT_DEVICE_ROLE } from '../stores/deviceConstants.js';
  import {
    buildReflectionFadeSpec, isQuarterTurnAngle, mirrorPointHorizontally,
    projectPointOntoAxis, reflectionMatrixTransform, rotatePointAround,
    rotatedBoxSize,
  } from './canvasControlTextGeometry.js';
  import {
    applyTextCaseMode, applyTextReadingOrientation, buildFontFeatureSettings,
    buildFontVariationSettings, buildIconTintStyle, buildTextFillLayerStyle,
    cssColor, customHitZoneStyle, getEnabledValueRows, lineCanvasFont,
    lineGeometry, lineLayerFor, normalizeFillMode, normalizeKey,
    normalizeTextCaseMode, parseHexColor, rgbaColor, safeSvgId, svgTextAnchorFor, textAlignFor,
    textCaseVariantCaps, usesIconTint, withFilter,
  } from './canvasControlStyles.js';
  import { resolveTextEffects } from './canvasControlTextEffects.js';
  import { resolveTextSettings } from './canvasControlTextSettings.js';
  import { resolveContentBox } from './canvasControlContentBox.js';
  import {
    buildBlockTextLayoutState, buildCustomFlowDecorationFor,
    buildCustomTextFlowLayout, measureCanvasLineWidth, measureFontMetrics,
    measureGlyphAdvance,
  } from './canvasControlTextLayout.js';
  import {
    choiceGroupLayout, choiceKey, choiceOrientation, choiceRows, choiceSelectionMode, choiceStyleDrawsFrame,
    choiceStyleOf, choiceStyleOnPanel, isChoiceGroupBehavior, measureChoiceLabel, selectedChoiceKeys,
  } from '../utils/choiceGroupLayout.js';
  import { resolveChoiceOption, standsOutFrom } from '../utils/choiceGroupStyle.js';
  import { lampCss, lampFaceCss } from '../utils/lampFace.js';
  import ChoiceGroup from './ChoiceGroup.svelte';
  import { animatedParts, thumbBox, thumbDirection, thumbEdges, thumbTransition } from '../utils/choiceGroupMotion.js';
  import { optionRankVars } from '../utils/optionStagger.js';
  const NO_CHOICE_PARTS = new Set();
  import {
    computeResizedRect, computeRotatedResizedRect, snapRectToGrid, snapToGridAxis,
    clientToPanelPoint, angleFromCenter, computeRotation, normalizeRotation,
    resizeHandleStyle,
  } from '../utils/transformMath.js';
  import { sortControlsForHitTest } from '../utils/controlOrder.js';
  import { getContext, setContext, untrack } from 'svelte';
  import { SCENE_STAGE } from '../stores/sceneStage.js';
  import { sceneControlOutput, mergeKeyframeOutputs, textSwitchTimes, sceneTouchesControl } from '../utils/sceneModel.js';
  import { drawnValueFor, ownValuePlay, liveDrawnValue } from '../utils/valueDrawn.js';
  import { VALUE_TARGET, sceneControlIds, sceneMoveReach } from '../utils/sceneFormat.js';
  import { PANEL_SURFACE_CONTEXT_KEY, colourUnderControl, hasLinearEdges, linearEdgeSources, withEdgeSources } from '../utils/linearEdges.js';
  import { pictureColour, pictureColourSources, withColourFollows, withPictureColourSources } from '../utils/pictureRecolour.js';
  import { activeControlSet, controlSetSources, CONTROL_SET_CONTEXT_KEY, CONTROL_SET_SOURCES_CONTEXT_KEY } from '../stores/controlSets.js';
  import { CONTROL_SET_LAMP_CONTEXT_KEY, resolveColourValue, resolveToken } from '../models/controlSets.js';
  import { SERIES_ROLES, chromeTone } from '../models/instrumentDesigns.js';
  import { macroGeometry, macroValue } from '../utils/macroLayout.js';
  import { macroKnobBaseRuntime, macroKnobBox, macroKnobControl, macroKnobHalo, macroKnobRuntime, macroKnobSignature, macroUsesSetKnob } from '../utils/macroKnob.js';
  import { resolveControlForSet, controlSetForControl } from '../models/controlSetFamilies.js';

  let {
    control: documentControl,
    sourceControl = documentControl,
    scale = 1,
    previewSessionOverride = null,
    previewParameterEditor = null,
    resolvedControlOverride = null,
    interactionRuntimeOverride = null,
    renderIdNamespace = '',
    editorInteractionEnabled = true,
    // Drawn as part of another control (a Macro's set knob): no control id in the DOM, so nothing that
    // finds controls by `data-control-id` finds it, and no pointer events.
    embedded = false,
    snapToGrid = false,
    gridSize = 10,
    gridOriginX = 0,
    gridOriginY = 0,
    panelLocked = false,
    allControls = [],
    panelWidth = 0,
    panelHeight = 0,
    onDragStart = null,
    onDragEnd = null,
    previewRole = '',
    // What a reader calls a performance control ("piano keyboard"), said in place of its role.
    previewRoleDescription = undefined,
    previewTabIndex = undefined,
    previewTooltip = '',
    previewImageRole = false,
    previewAriaLabel = '',
    previewAriaDisabled = undefined,
    previewAriaChecked = undefined,
    previewAriaExpanded = undefined,
    previewAriaHasPopup = undefined,
    previewMenuBar = null,
    previewAriaValueNow = undefined,
    previewAriaValueMin = undefined,
    previewAriaValueMax = undefined,
    previewAriaValueText = undefined,
    previewValueField = null,
    previewEditableFields = null,
    previewKeyboardFocus = false,
    // A field on this control's screen is being edited, and the keys type into it (hostKeys.js).
    previewEditing = false,
    previewHighlighted = false,
    onpreviewpointerenter = null,
    onpreviewpointerleave = null,
    onpreviewpointermove = null,
    onpreviewpointerdown = null,
    onpreviewwheel = null,
    onpreviewfocus = null,
    onpreviewblur = null,
    onpreviewkeydown = null,
    onpreviewkeyup = null,
    onpreviewvaluefieldinput = null,
    onpreviewvaluefieldkeydown = null,
    onpreviewvaluefieldfocus = null,
    onpreviewvaluefieldblur = null,
    onpreviewfieldinput = null,
    onpreviewfieldkeydown = null,
    onpreviewfieldfocus = null,
    onpreviewfieldblur = null,
    previewTextField = null,
    onpreviewtextinput = null,
    onpreviewtextkeydown = null,
    onpreviewtextfocus = null,
    onpreviewtextblur = null,
    previewListboxFilter = null,
    onpreviewlistboxfilter = null,
    // --- Nesting (all inert for un-nested/top-level controls) ---
    panelControls = [],
    // The controls that share this one's COORDINATE FRAME, and the bounds of that frame. A
    // container hands both to its children (its own child list, its own content box); a top-level
    // control is handed neither and falls back to `allControls` and the panel, which is exactly
    // what its frame is. See utils/canvasDragFrame.js for why this is a frame and not a
    // conversion — `allControls` deliberately stays the panel's top-level list, because the LCD
    // and pixel-display renderers use it to resolve a data source by name and that lookup is not
    // a geometry question.
    frameControls = null,
    frameSize = null,
    parentOffset = { x: 0, y: 0 },
    parentChainIds = [],
    parentGrid = null,
    layoutPosition = null,
    childPreviewPropsFor: previewForChild = null,
  } = $props();

  // A parent hover changes the spread of preview props. Track the callback by identity
  // so that change alone does not resolve every child again. Each child still reads
  // its own live session when the template calls the callback.
  const childPreviewPropsFor = $derived(previewForChild);

  // The control as the document holds it may say '{accent}' where a colour goes (a control-set
  // token, models/controlSets.js). Everything below renders the RESOLVED tree; `documentControl`
  // is what the document says and is what edits are written against. A surface that renders a
  // panel of its own — the preview, the Player — provides its panel's set through context; the
  // editor canvas takes the active panel's. Copy-on-write, so a control without references is
  // the same object it always was.
  const contextControlSet = getContext(CONTROL_SET_CONTEXT_KEY) ?? null;
  const contextSetSources = getContext(CONTROL_SET_SOURCES_CONTEXT_KEY) ?? null;
  let controlSet = $derived(controlSetForControl(documentControl,
    typeof contextControlSet === 'function' ? contextControlSet() : $activeControlSet,
    typeof contextSetSources === 'function' ? contextSetSources() : $controlSetSources));
  // The set's series of voices, for the instruments that colour lanes and nodes from a palette
  // rather than from one property each (Macro, Orbit, Timbre, Constraint). Graphite's series is
  // their old built-in palette, and a set that names none falls back to it.
  let seriesPalette = $derived(SERIES_ROLES.map((role) => resolveToken(role, controlSet) ?? null));
  // The fixed greys an instrument draws around its readout (header plates, edges, idle lamps),
  // moved onto the set's own face and lettering. Under Graphite each is itself.
  let instrumentTone = $derived(chromeTone(resolveToken('instrument.face', controlSet), resolveToken('instrument.text', controlSet)));
  // The set's family patch first (a knob gets its cap, a button its finish), then the tokens —
  // models/controlSetFamilies.js. The set's lamp goes into context for every material filter
  // drawn under this control, so all of them are lit from the panel's one light.
  // The same control under the same set comes out as the same object it did last time. This
  // component reads its props through the surface's spread (`{...previewPropsFor(control)}`), so
  // every derived here that reads one runs again whenever anything that spread reads changes, which
  // is the panel, which a write to any control replaces. The set's family patch copies the control,
  // so each of those runs made a new one and everything drawn from it was worked out again: every
  // control on the panel, for one meter's value (Storm's 380, 3 frames a second, 2026-12-03). Kept
  // per source object, so a control that changed is resolved afresh.
  const resolvedForSet = new WeakMap();
  function forSet(source, set) {
    if (!source || typeof source !== 'object') return resolveControlForSet(source, set);
    const kept = resolvedForSet.get(source);
    if (kept && kept.set === set) return kept.out;
    const out = resolveControlForSet(source, set);
    resolvedForSet.set(source, { set, out });
    return out;
  }
  let control = $derived(forSet(documentControl, controlSet));
  setContext(CONTROL_SET_LAMP_CONTEXT_KEY, () => controlSet?.lamp ?? null);

  // Editable value fields resolve per part role. `previewEditableFields` is a
  // role→descriptor map (used by the two-value Range spinner for lowField /
  // highField); the older single `previewValueField` still serves the
  // `valueField` role (Number, InteractiveTestSurface).
  function editableInputForPart(part) {
    if (!previewInteractive) return null;
    const role = part?.role;
    const field = (previewEditableFields && previewEditableFields[role]) ? previewEditableFields[role] : (role === 'valueField' ? previewValueField : null);
    // A Number's or a Range's Demo (utils/spinnerMotion.js) shows its numbers in the field, drawn only.
    if (field && spinnerLive && spinnerDemoValues) {
      const shown = role === 'lowField' ? spinnerDemoValues.start : role === 'highField' ? spinnerDemoValues.end : spinnerDemoValues.value;
      if (shown !== undefined) return { ...field, value: spinnerFieldText(shown) };
    }
    return field;
  }
  /** A spinner's number as its field writes it: the step's decimals. */
  function spinnerFieldText(v) {
    const places = Math.min(4, Math.max(0, (String(getRangeStep(control?._children?.Behavior)).split('.')[1] ?? '').length));
    return Number(v).toFixed(places);
  }

  function editableHandlerForPart(part, kind) {
    if (!previewInteractive) return null;
    const role = part?.role;
    if (previewEditableFields && previewEditableFields[role]) {
      const roleAware = {
        input: onpreviewfieldinput,
        keydown: onpreviewfieldkeydown,
        focus: onpreviewfieldfocus,
        blur: onpreviewfieldblur,
      }[kind];
      return roleAware ? (event) => roleAware(role, event) : null;
    }
    if (role === 'valueField') {
      return {
        input: onpreviewvaluefieldinput,
        keydown: onpreviewvaluefieldkeydown,
        focus: onpreviewvaluefieldfocus,
        blur: onpreviewvaluefieldblur,
      }[kind];
    }
    return null;
  }

  // --- Derived data from sections ---
  let core = $derived(getSection(control, 'Core'));
  // A form draws the control, or, for a button or switch, its own parts (models/buttonDeviceParts.js),
  // which the form frame lays out the same way, caption and all.
  let hasAnatomy = $derived(!!anatomyForm(core?.controlType, core?.controlForm) || buttonDeviceDrawn(renderControl) || meterDeviceDrawn(renderControl));
  let transform = $derived(getSection(control, 'Transform'));
  let isCustomComponent = $derived(String(core?.controlType ?? '') === 'CustomComponent');
  // Which body renderer draws this control, if one does: '' for the many that are drawn from
  // their sections alone. One value for all thirty-three branches below; see ownRendererKind.
  let ownRenderer = $derived(ownRendererKind(core?.controlType));
  let isTextInput = $derived(String(core?.controlType ?? '') === 'TextInput');
  // Drawn in Preview or the plug-in, where a component's own motion plays (utils/motionSources.js motionDrawn).
  let onPreviewSurface = $derived(previewSessionOverride != null);
  // TextInput: an editable <input> styled from the Text/Font/ContentLayout
  // sections. Value + placeholder come from the preview surface.
  function argbCss(hex, fallback) {
    const s = String(hex ?? '').replace(/^#/, '').trim();
    if (/^[0-9a-fA-F]{8}$/.test(s)) {
      return `rgba(${parseInt(s.slice(2, 4), 16)},${parseInt(s.slice(4, 6), 16)},${parseInt(s.slice(6, 8), 16)},${parseInt(s.slice(0, 2), 16) / 255})`;
    }
    if (/^[0-9a-fA-F]{6}$/.test(s)) {
      return `rgba(${parseInt(s.slice(0, 2), 16)},${parseInt(s.slice(2, 4), 16)},${parseInt(s.slice(4, 6), 16)},1)`;
    }
    return fallback;
  }
  let tiValue = $derived(String(previewTextField?.value ?? control?._children?.Behavior?.defaultValue ?? ''));
  // The Text input's motion (utils/textInputMotion.js; editor/TextInputMotion.svelte), in Preview and the
  // plug-in only. Its Demo types into the field in place of the value (drawn: only a commit sends, and it
  // commits nothing), in Preview only (`__testSignals`); a hand in the field takes it over.
  let tiSection = $derived(isTextInput ? (renderControl?._children?.TextInput ?? null) : null);
  let { motion: tiMotion, live: tiLive } = $derived(motionDrawn('TextInput', tiSection, onPreviewSurface));
  let tiDemoText = $state(null);
  let tiFocused = $state(false);
  let tiTyped = $state(null);
  let tiKeys = $state(0);
  let tiPlaceholder = $derived(String(previewTextField?.placeholder ?? control?._children?.Text?.content ?? ''));
  let tiStyle = $derived.by(() => {
    const font = control?._children?.Text?._children?.Font ?? null;
    const cl = control?._children?.ContentLayout ?? null;
    const colour = argbCss(control?._children?.Text?._children?.Fill?.colour, 'rgba(224,224,224,1)');
    const align = String(cl?.horizontalAlign ?? 'left');
    const decorations = [font?.underline && 'underline', font?.strikethrough && 'line-through', font?.overline && 'overline'].filter(Boolean);
    const caseMode = normalizeTextCaseMode(font?.caseMode);
    return `color:${colour};`
      + `font-family:${String(font?.family ?? 'Arial')};`
      + `font-size:${Math.max(6, Number(font?.size) || 12)}px;`
      + `font-weight:${Number(font?.weightValue) || 400};`
      + `font-style:${font?.style === 'Italic' ? 'italic' : 'normal'};`
      + `letter-spacing:${numberOr(font?.letterSpacing, 0)}px;word-spacing:${numberOr(font?.wordSpacing, 0)}px;`
      + `font-feature-settings:${buildFontFeatureSettings(font) || 'normal'};`
      + `font-variation-settings:${buildFontVariationSettings(font?.variationAxes) || 'normal'};`
      + `font-variant-caps:${textCaseVariantCaps(caseMode)};`
      + `text-transform:${['uppercase', 'lowercase'].includes(caseMode) ? caseMode : 'none'};`
      + `text-decoration-line:${decorations.join(' ') || 'none'};`
      + `text-decoration-thickness:${Math.max(0, numberOr(font?.underlineThickness, 1))}px;`
      + `text-underline-offset:${numberOr(font?.underlineOffset, 0)}px;`
      + `text-decoration-color:${font?.underlineColour ? argbCss(font.underlineColour, colour) : colour};`
      + `text-align:${align};`
      + `padding:${Math.max(0, numberOr(cl?.paddingTop, 4))}px ${Math.max(0, numberOr(cl?.paddingRight, 8))}px ${Math.max(0, numberOr(cl?.paddingBottom, 4))}px ${Math.max(0, numberOr(cl?.paddingLeft, 8))}px;`;
  });
  // Design view needs the same authored parent choices as Preview, otherwise
  // dependent lists appear empty until interaction mode is entered.
  let designChoiceSession = $derived(previewSessionOverride == null && dependsOnId(control)
    ? applyPanelDependentChoices(flatControls(allControls), {})?.[control?._children?.Core?.id] ?? null
    : null);
  let previewSession = $derived(previewSessionOverride ?? designChoiceSession);
  // A running keyframe animation, or the Animation tab's playhead, rides in with the session so
  // the resolver can pose the control (stores/keyframeOverlays.js). Null when nothing is running.
  let keyframeOverlay = $derived($keyframeOverlays[core?.id] ?? null);
  let appliedPreviewSession = $derived.by(() => {
    const base = previewSession?.enabled === false ? {} : previewSession;
    return keyframeOverlay ? { ...(base ?? {}), keyframeOverlay } : base;
  });
  let interactiveRenderingEnabled = $derived(isCustomComponent || previewSessionOverride !== null || editorInteractionEnabled === false);
  let shouldResolveInteractive = $derived(interactiveRenderingEnabled && resolvedControlOverride == null && interactionRuntimeOverride == null);
  // shareUnchanged: what the resolution left as it was is the control's own shared objects again,
  // not a copy each (interactionRuntime.js, reshareUnchanged); nothing here writes into it.
  let resolvedInteractive = $derived(shouldResolveInteractive ? resolveInteractiveControl(control, appliedPreviewSession, { shareUnchanged: true }) : null);
  // --- The Number's and the Range's motion (utils/spinnerMotion.js; editor/SpinnerMotion.svelte) -------
  // In Preview and the plug-in only. Its Demo's values are drawn from a COPY of the session holding them,
  // resolved here, so the fields, the states and the text engine's effects follow while the session itself
  // is never written and nothing is sent; in Preview only (`__testSignals`). The section is read from the
  // control as the surface gives it, not as drawn, so the Demo cannot feed itself.
  let spinnerRange = $derived(String(core?.controlType ?? '') === 'Range');
  let spinnerSection = $derived(['Number', 'Range'].includes(String(core?.controlType ?? '')) ? ((resolvedControlOverride ?? control)?._children?.Spinner ?? null) : null);
  let { motion: spinnerMotion, live: spinnerLive } = $derived(motionDrawn('Spinner', spinnerSection, onPreviewSurface));
  let spinnerDemoValues = $state(null);
  let spinnerDemoSession = $derived(spinnerLive && spinnerDemoValues ? {
    ...(appliedPreviewSession ?? {}),
    ...(spinnerRange
      ? { startValueOverrideEnabled: true, startValueOverride: spinnerDemoValues.start, endValueOverrideEnabled: true, endValueOverride: spinnerDemoValues.end }
      : { valueOverrideEnabled: true, valueOverride: spinnerDemoValues.value }),
  } : null);
  let spinnerResolved = $derived(spinnerDemoSession ? resolveInteractiveControl(control, spinnerDemoSession, { shareUnchanged: true }) : null);
  let renderControlBase = $derived(
    (spinnerResolved ? forSet(spinnerResolved.control, controlSet) : null)
      ?? (resolvedControlOverride ? forSet(resolvedControlOverride, controlSet) : null)
      ?? resolveLinkedEnvelope(interactiveRenderingEnabled ? (resolvedInteractive?.control ?? control) : control, allControls)
  );
  // --- The Tab container's motion (utils/tabMotion.js; editor/TabMotion.svelte) ---------------------------
  // In Preview and the plug-in only. Its Demo's page is drawn from a COPY of the container on that page (the
  // tab lit, and the children on it shown), so the session is never written and nothing is sent; in Preview
  // only (`__testSignals`). The section is read from the control as the surface gives it, not as drawn.
  let tabSection = $derived(String(core?.controlType ?? '') === 'TabContainer' ? ((resolvedControlOverride ?? control)?._children?.TabContainer ?? null) : null);
  let { motion: tabMotion, live: tabLive } = $derived(motionDrawn('TabContainer', tabSection, onPreviewSurface));
  // --- The Menu Bar's motion (utils/menuBarMotion.js; editor/MenuBarMotion.svelte) --------------------------
  // In Preview and the plug-in only. Its Demo's title is drawn lit, as if its menu had opened (the renderer's
  // `lit`), and nothing opens or runs; in Preview only (`__testSignals`). Read as the surface gives it.
  let menuBarSection = $derived(String(core?.controlType ?? '') === 'MenuBar' ? ((resolvedControlOverride ?? control)?._children?.MenuBar ?? null) : null);
  let { motion: menuBarMotion, live: menuBarLive } = $derived(motionDrawn('MenuBar', menuBarSection, onPreviewSurface));
  let menuBarDemoLit = $state(null);
  let menuBarTitleIds = $derived(menuBarLive && menuBarMotion?.demo !== 'off'
    ? barTitles(withRowState(menuBarSection?.rows ?? [], previewMenuBar?.states ?? null)).filter((title) => !title.separator && title.enabled).map((title) => title.id)
    : []);
  let tabDemoIndex = $state(null);
  let renderControl = $derived(tabLive && tabDemoIndex != null && renderControlBase?._children?.TabContainer
    ? { ...renderControlBase, _children: { ...renderControlBase._children, TabContainer: { ...renderControlBase._children.TabContainer, pageIndex: tabDemoIndex } } }
    : renderControlBase);
  let interactionRuntime = $derived(
    spinnerResolved?.runtime
      ?? interactionRuntimeOverride
      ?? (interactiveRenderingEnabled ? (resolvedInteractive?.runtime ?? null) : null)
  );
  // The keyframe player (utils/keyframePlayer.js) wants to know when the states or the value
  // change — not every frame the overlay changes — so it is fed strings that only change then.
  // This drawing of the control, to the player: the tab's stage draws the same control under the
  // same id, and its leaving must not take the canvas's player with it.
  const keyframeOwner = {};
  let keyframeStatesKey = $derived((interactionRuntime?.activeStates ?? []).join('|'));
  let keyframeValueKey = $derived(interactionRuntime?.signals?.valueNormalized ?? null);
  let keyframesEnabled = $derived(previewSession?.animationsEnabled !== false && getSection(control, 'Animations')?.enabled !== false);
  $effect(() => {
    const id = core?.id;
    if (!id || !interactiveRenderingEnabled) return;
    syncKeyframePlayer(id, control, {
      activeStates: keyframeStatesKey ? keyframeStatesKey.split('|') : [],
      valueNormalized: keyframeValueKey,
      enabled: keyframesEnabled,
      owner: keyframeOwner,
    });
  });
  onDestroy(() => { if (core?.id) disposeKeyframePlayer(core.id, keyframeOwner); });
  // A Macro whose knob follows the set hosts the set's Knob, drawn by this same component
  // (utils/macroKnob.js). The knob is rebuilt only when its box or what it takes from the set
  // changes, never as the Macro turns: the key is a string, so an unchanged key notifies nothing,
  // and the value goes in as a runtime. The set is keyed by content, not identity, since a document
  // set can arrive as a new object on any change to the panel, and by all of its colours, which the
  // knob and its ring read (macroKnobSignature).
  let macroKnobKey = $derived(ownRenderer === 'Macro' && macroUsesSetKnob(renderControl)
    ? macroKnobSignature(renderControl, macroKnobBox(macroGeometry(displayW, displayH, renderControl), renderControl), controlSet)
    : '');
  let macroKnob = $derived.by(() => {
    if (!macroKnobKey) return null;
    return untrack(() => macroKnobControl(renderControl, macroKnobBox(macroGeometry(displayW, displayH, renderControl), renderControl), controlSet));
  });
  let macroKnobList = $derived(macroKnob ? [macroKnob] : []);
  // A dark knob on the Macro's dark face sits on a ring of the set's display light.
  let macroKnobRing = $derived.by(() => {
    if (!macroKnob) return '';
    const lit = untrack(() => macroKnobHalo(macroKnob, controlSet));
    if (!lit) return '';
    const [r, g, b] = [2, 4, 6].map((i) => parseInt(lit.slice(i, i + 2), 16));
    const t = macroKnob._children.Transform;
    return `left:${t.x}px; top:${t.y}px; width:${t.width}px; height:${t.height}px; background:radial-gradient(circle closest-side, rgba(${r},${g},${b},0) 62%, rgba(${r},${g},${b},0.5) 74%, rgba(${r},${g},${b},0.16) 88%, rgba(${r},${g},${b},0) 100%);`;
  });
  let macroKnobBase = $derived(macroKnobBaseRuntime(macroKnob));
  // Where the Macro's Demo has its knob (MacroRenderer, utils/macroMotion.js), handed up so the set's
  // knob turns with it: drawn only, never the Macro's value. It moves every frame, as a hand does, so
  // the knob takes it as a hand's: with its transitions off, which a new value each frame would
  // otherwise restart before they moved it.
  let macroDemoValue = $state(null);
  let macroKnobState = $derived(macroKnob
    ? macroKnobRuntime(macroKnobBase, Number.isFinite(drawnValue) ? drawnValue : Number.isFinite(macroDemoValue) ? macroDemoValue : (renderControl?._children?.Macro?.__value ?? macroValue(renderControl)), previewSession?.dragging === true || Number.isFinite(macroDemoValue))
    : null);
  let svgIdSeed = $derived.by(() => {
    const baseId = safeSvgId(core?.id);
    const namespace = safeSvgId(renderIdNamespace);
    return namespace ? `${namespace}-${baseId}` : baseId;
  });
  let renderTransform = $derived(getSection(renderControl, 'Transform') ?? transform);
  // A choice group draws its Background as a frame in the segmented style only; the others draw
  // their options on the panel, or each on a key of its own (ChoiceGroup.svelte).
  let background = $derived(
    isChoiceGroupBehavior(getSection(renderControl, 'Behavior')) && !choiceStyleDrawsFrame(choiceStyleOf(getSection(renderControl, 'Behavior')))
      ? null
      : getSection(renderControl, 'Background')
  );
  let text = $derived(getSection(renderControl, 'Text'));
  // Radio items need the authored base/state tree, with the same set tokens resolved
  // as the main control. Raw tokens are not valid renderer colours.
  let resolvedSourceControl = $derived(forSet(sourceControl, controlSet));
  let sourceBackground = $derived(getSection(resolvedSourceControl, 'Background') ?? background);
  let sourceText = $derived(getSection(resolvedSourceControl, 'Text') ?? text);
  let icon = $derived(getSection(renderControl, 'Icon'));
  // A choice group whose options sit on the panel (radio, LED, tabs) draws no face, so the face's
  // effects (a set's drop shadow) would fall on its bare labels and rings; a row of keys keeps them.
  let effects = $derived(
    isChoiceGroupBehavior(getSection(renderControl, 'Behavior')) && choiceStyleOnPanel(choiceStyleOf(getSection(renderControl, 'Behavior')))
      ? null
      : getSection(renderControl, 'Effects')
  );
  let contentLayout = $derived(getSection(renderControl, 'ContentLayout'));
  let behavior = $derived(getSection(renderControl, 'Behavior'));
  let valueSection = $derived(getSection(renderControl, 'Value'));
  let statesSection = $derived(getSection(renderControl, 'States'));
  let sourceBehavior = $derived(getSection(sourceControl, 'Behavior') ?? behavior);
  let sourceValueSection = $derived(getSection(resolvedSourceControl, 'Value') ?? valueSection);
  let sourceStatesSection = $derived(getSection(resolvedSourceControl, 'States') ?? statesSection);
  let buttonType = $derived(String(sourceBehavior?.buttonType ?? behavior?.buttonType ?? '').trim().toLowerCase());
  // Cascading selectors: rows visible under the parent selector's current value
  // (a no-op unless this control has Value.dependsOn set).
  let valueRows = $derived(visibleChoiceRows(
    getEnabledValueRows(sourceValueSection ?? valueSection),
    previewSession?.dependsParentValue,
    dependsOnId(renderControl),
  ));
  let isRadioGroupControl = $derived(buttonType === 'radio');
  let isComboboxControl = $derived(buttonType === 'combobox');
  let isListboxControl = $derived(buttonType === 'listbox');
  // The control the listbox renderer draws — with its rows reduced to the
  // parent value so render + hit-test stay aligned.
  let listboxRenderControl = $derived(dependentControl(renderControl, previewSession?.dependsParentValue));
  // Multi-select set for the listbox renderer (null unless multiSelect is on).
  let listboxMultiSet = $derived.by(() => {
    if (!isListboxControl || (renderControl?._children?.Listbox?.multiSelect !== true)) return null;
    const arr = previewSession?.listboxSelected;
    return new Set((Array.isArray(arr) ? arr : listboxDefaultSelectedValues(listboxRenderControl)).map((v) => String(v)));
  });
  // Now-playing (recalled) row for the ▶ marker (only when nowPlaying is on).
  let listboxNowPlaying = $derived.by(() => {
    if (!isListboxControl || renderControl?._children?.Listbox?.nowPlaying !== true) return undefined;
    const np = previewSession?.listboxNowPlaying;
    return (np !== undefined && np !== '') ? np : undefined;
  });
  let renderParts = $derived(getSection(renderControl, 'Parts'));
  let designer = $derived(getSection(renderControl, 'Designer'));
  let hitZones = $derived(getSection(renderControl, 'HitZones'));
  let showCustomHitZones = $derived(
    String(core?.controlType ?? '') === 'CustomComponent'
    && editorInteractionEnabled
    && designer?.preview?.showHitZones === true
  );
  let customHitZoneEntries = $derived.by(() =>
    Object.entries(hitZones?._children ?? {})
      .filter(([, zone]) => zone?.enabled !== false && zone?.visibleInEditor !== false)
      .sort((left, right) => numberOr(left?.[1]?.priority, 0) - numberOr(right?.[1]?.priority, 0))
  );
  // Parts a state can show or hide WITH a fade (an animation on `Parts.<name>.visible`, read from
  // the catalog's union of what could animate). Such a part stays in the list while hidden and is
  // drawn `visibility: hidden; opacity: 0` — a part that is not there has nothing to fade from.
  // A control with states or animations is never baked (staticPartBaking.js), so these stay live.
  let fadeableParts = $derived.by(() => {
    const names = new Set();
    for (const [name, bucket] of interactionRuntime?.transitions?.partTransitions ?? []) {
      if (bucket?.visibility) names.add(name);
    }
    return names;
  });
  // A combined shape's operands are drawn by the shape (utils/booleanGroups.js), not as themselves.
  let renderPartEntries = $derived.by(() =>
    drawnPartEntries(Object.entries(renderParts?._children ?? {}))
      .filter(([partName, part]) => part?.visible !== false || fadeableParts.has(partName))
      .sort((left, right) => numberOr(left?.[1]?.zIndex, 0) - numberOr(right?.[1]?.zIndex, 0))
  );
  let isSliderControl = $derived(
    String(sourceBehavior?.family ?? behavior?.family ?? '').trim().toLowerCase() === 'range'
    && String(sourceBehavior?.role ?? behavior?.role ?? '').trim().toLowerCase() === 'slider'
  );
  // A slider's, a button's, a meter's, a crossfader's and a ribbon's own parts are drawn by their renderers, not as free parts.
  let visiblePartEntries = $derived.by(() => (
    isSliderControl
      ? renderPartEntries.filter(([partName]) => !SLIDER_SEMANTIC_PARTS.has(String(partName)))
      : BUTTON_DEVICE_TYPES.has(String(core?.controlType ?? ''))
        ? renderPartEntries.filter(([partName]) => !isButtonDevicePart(partName))
        : METER_DEVICE_TYPES.has(String(core?.controlType ?? ''))
          ? renderPartEntries.filter(([partName]) => !isMeterDevicePart(partName))
          : CROSSFADER_DEVICE_TYPES.has(String(core?.controlType ?? ''))
            ? renderPartEntries.filter(([partName]) => !isCrossfaderDevicePart(partName))
            : RIBBON_DEVICE_TYPES.has(String(core?.controlType ?? ''))
              ? renderPartEntries.filter(([partName]) => !isRibbonDevicePart(partName))
              : renderPartEntries
  ));
  // Parts that nothing can ever change are compiled to one SVG and drawn as a single element.
  // On the GAIA panel that is 2,821 of 3,295 parts: 12,025 surface DOM nodes become 5,509 and the
  // load halves. bakeStaticPartEntries returns its input untouched whenever it cannot help, so
  // this needs no condition of its own — the rules all live in staticPartBaking.js.
  //
  // Note where this ISN'T: the component creator renders parts through InteractivePartRenderer
  // directly rather than through CanvasControl, so authoring always sees real, separate layers.
  // That is not an accident of this code, but it is load-bearing, and componentCreatorParts.test.js
  // is what stops it becoming one.
  // A picture in a colour of its own (utils/pictureRecolour.js): drawn recoloured once its pixels are
  // worked out, before the outline is mixed and before the parts that never change are baked, so both
  // see the colour; until then the part recolours itself.
  let followedPartEntries = $derived(withColourFollows(visiblePartEntries, new Map(Object.entries(renderParts?._children ?? {}))));
  let colourSources = $state(null);
  $effect(() => {
    const entries = followedPartEntries;
    if (!entries.some(([, part]) => pictureColour(part))) {
      colourSources = null;
      return undefined;
    }
    let live = true;
    pictureColourSources(entries).then((sources) => { if (live) colourSources = sources.size ? sources : null; });
    return () => { live = false; };
  });
  let colouredPartEntries = $derived(withPictureColourSources(followedPartEntries, colourSources));
  // A picture marked to have its edge mixed in linear light (utils/linearEdges.js, the Blender add-on's
  // parts that stay put): drawn with that edge worked out for the colour under this control, once
  // its pictures are read; until then, and wherever nothing is marked, as it is.
  const contextPanel = getContext(PANEL_SURFACE_CONTEXT_KEY) ?? null;
  let edgeParts = $derived.by(() => {
    const parts = Object.values(documentControl?._children?.Parts?._children ?? {});
    return parts.some(hasLinearEdges) ? parts.sort((left, right) => numberOr(left?.zIndex, 0) - numberOr(right?.zIndex, 0)) : null;
  });
  let edgeBackdrop = $derived(edgeParts
    ? colourUnderControl(typeof contextPanel === 'function' ? contextPanel() : $activePanel, documentControl)
    : null);
  let edgeSources = $state(null);
  $effect(() => {
    const parts = edgeParts;
    const backdrop = edgeBackdrop;
    if (!parts || !backdrop) {
      edgeSources = null;
      return undefined;
    }
    let live = true;
    (async () => {
      // In their colours first: the edge is mixed for the colour it is drawn in.
      const entries = withColourFollows(parts.map((part) => [part.name, part]));
      const coloured = withPictureColourSources(entries, await pictureColourSources(entries)).map(([, part]) => part);
      return linearEdgeSources(coloured, backdrop);
    })().then((sources) => { if (live) edgeSources = sources.size ? sources : null; });
    return () => { live = false; };
  });
  let renderedPartEntries = $derived.by(() =>
    bakeStaticPartEntries(renderControl, withEdgeSources(colouredPartEntries, edgeSources), displayW, displayH));
  let isSelected = $derived(core?.id != null && $selectedComponentIds.has(core.id));
  // The layer's colour code, if it has one. This is where colour coding actually earns its keep:
  // in the dock you already know which layer you are looking at, on the canvas you do not, and
  // "why won't this move" answers itself when the outline is the locked layer's colour.
  let layerTint = $derived($layerTints.size === 0
    ? null
    : ($layerTints.get(normalizeLayerName(core?.layer)) ?? null));
  let isKeyObject = $derived(core?.id != null && $keyObjectId === core.id && $selectedComponentIds.size > 1);
  let isLocked = $derived(core?.locked === true);
  let isVisible = $derived(core?.visible !== false);
  let isEditorLocked = $derived(panelLocked || isLocked);
  let renderOpacity = $derived(renderTransform?.opacity ?? transform?.opacity ?? 1);
  let renderScale = $derived(renderTransform?.scale ?? transform?.scale ?? 1);
  let interactionDebugEnabled = $derived(interactiveRenderingEnabled && previewSession?.autoDebug === true);
  let interactionDebugSummary = $derived.by(() => {
    if (!interactionDebugEnabled) return '';

    const segments = [];
    if (interactionRuntime?.activeStates?.length) {
      segments.push(interactionRuntime.activeStates.join(' + '));
    }

    const family = interactionRuntime?.signals?.family;
    const role = String(interactionRuntime?.signals?.role ?? '').trim().toLowerCase();
    if (family === 'range' && role === 'slider') {
      segments.push(`value:${String(interactionRuntime?.signals?.valueDisplay ?? interactionRuntime?.signals?.valueRaw ?? '-')}`);
      segments.push(`handle:${String(interactionRuntime?.signals?.activeHandle ?? '-')}`);
    } else if (family === 'range' || family === 'select') {
      segments.push(`value:${String(interactionRuntime?.signals?.valueRaw ?? '-')}`);
    }

    return segments.join(' | ');
  });
  // --- Mouse section (cursor, click interception, hit shape, focus) ---
  // Applied on the preview/runtime surface only. In the editor the same
  // properties would fight the tools you edit with: `interceptClicks: false`
  // would make a control unselectable, an ellipse hit shape would clip its own
  // resize handles, and a custom cursor would mask the move/resize affordances.
  // The author sets what the finished panel does; the editor stays editable.
  // renderControl, not the raw control: a state that changes the cursor or
  // makes something focusable should take effect while that state is active.
  let mouseSection = $derived(getMouseSection(renderControl ?? control));
  let mouseAppliesToSurface = $derived(editorInteractionEnabled === false);
  // Behavior rides alongside for the value-flow question: a display is not a tab stop, whatever
  // the Mouse tab says, because focusing something that cannot be operated swallows the Tab press
  // that was heading for the next real control.
  let flowBehavior = $derived((renderControl ?? control)?._children?.Behavior ?? null);
  let mouseFocusable = $derived(mouseAppliesToSurface && isFocusableFor(mouseSection, flowBehavior));
  let mouseCursorCSS = $derived(mouseAppliesToSurface ? resolveCursorCss(mouseSection) : '');
  let mouseClipCSS = $derived(mouseAppliesToSurface ? resolveHitTestClipPath(mouseSection) : '');
  // A display is transparent to the pointer, whatever the Mouse tab says — clicks pass through to
  // whatever sits behind it, and it has no hover. See utils/displayMode.js for the trade.
  let mouseBlocksPointer = $derived(mouseAppliesToSurface && !acceptsPointerFor(mouseSection, flowBehavior));
  let mouseChildrenTakePointer = $derived(mouseAppliesToSurface && childrenAcceptPointer(mouseSection));
  // A component carrying panel knobs (utils/sliderControlPart.js) is one focusable element where the
  // panel had one per knob, so the preview's keyboard focus ring moves off it onto the knob that holds
  // its focus — the ring the panel knob itself wore.
  let carriesKnobs = $derived(isCustomComponent && hasSliderControlParts(control));
  let mouseFocusOutline = $derived(mouseAppliesToSurface && showsFocusOutline(mouseSection));
  let mouseRaisesOnClick = $derived(mouseAppliesToSurface && raisesOnClick(mouseSection));

  // bringToFrontOnClick. Component-local state, so it lasts exactly as long as
  // the preview does and leaves nothing behind in the document — overlapping
  // controls come back in their authored order when preview stops, the same
  // promise the rest of preview makes.
  let raisedInPreview = $state(false);
  let mouseRaiseCSS = $derived(raisedInPreview ? 'z-index:2147483000;' : '');

  function handleMouseSectionPointerDown(event) {
    if (mouseRaisesOnClick) raisedInPreview = true;
    onpreviewpointerdown?.(event);
  }

  // Dropping out of preview clears the raise, so re-entering starts level.
  $effect(() => {
    if (!mouseAppliesToSurface && raisedInPreview) raisedInPreview = false;
  });

  // The tooltip and a display's accessible name belong to the panel being USED, not authored — the
  // Core tab says "in preview and in the player" and they are the same surface. Deliberately a
  // wider gate than `previewInteractive` below: a meter and a label have no role and take no focus,
  // and they are exactly the controls somebody wants to annotate.
  //
  // BOTH ARRIVE AS PROPS, like every other preview attribute, and that is not tidiness. Reading the
  // control directly here looks equivalent and is not: a CanvasControl rendered WITHOUT preview
  // props still has the control, so the role fired while the label — a prop — stayed empty, and
  // folded scenery grew `role="img"` with no name on it. Worse than the field doing nothing. One
  // source per attribute is what stops the two halves of a pair disagreeing.
  let inPreview = $derived(editorInteractionEnabled === false);

  let previewInteractive = $derived(
    editorInteractionEnabled === false
    && (
      !!previewRole
      || previewTabIndex !== undefined
      // A control the author marked focusable is interactive by that fact
      // alone, even with no role and no handlers — otherwise ticking Focusable
      // on a plain label would silently do nothing.
      || mouseFocusable
      || mouseRaisesOnClick
      // The child-clicks rule is scoped to .preview-interactive so it cannot
      // reach the editor's selection path; a container that turns it on has
      // to carry that class or the setting would quietly do nothing.
      || mouseChildrenTakePointer
      || onpreviewpointerenter != null
      || onpreviewpointerleave != null
      || onpreviewpointermove != null
      || onpreviewpointerdown != null
      || onpreviewwheel != null
      || onpreviewfocus != null
      || onpreviewblur != null
      || onpreviewkeydown != null
      || onpreviewkeyup != null
    )
  );

  // The surface's own tab index wins when it set one — it knows about roles and
  // handle counts. The Mouse section fills in for everything else.
  let effectiveTabIndex = $derived(
    resolveSurfaceTabIndex(mouseSection, flowBehavior, previewTabIndex)
  );

  // --- Drag state (internal $state per feedback) ---
  let isDragging = $state(false);
  let dragStartMouse = $state({ x: 0, y: 0 });
  let dragStartPos = $state({ x: 0, y: 0 });
  // A drag only engages after the pointer travels a few SCREEN pixels.
  // Without the threshold, the hand jitter inside an ordinary click moves the
  // control — by whole panel units when zoomed out — and dirties the document.
  const DRAG_ENGAGE_SCREEN_PX = 4;
  let dragEngaged = $state(false);
  // Space held during a drag keeps the control in its current parent
  // (Figma's convention). Alt is busy: Alt+drag leaves a copy behind.
  // Space isn't a MouseEvent modifier, so it's tracked via key listeners
  // that live only for the duration of the drag.
  let dragSpaceHeld = false;
  function handleDragSpaceKey(e) {
    if (e.key === ' ') dragSpaceHeld = e.type === 'keydown';
  }
  let rootElement = $state(null);
  let cancelPendingClickSwallow = null;

  /** Consume only the click generated by the mouseup that just ended a
   * gesture. A following user click starts with mousedown, which disarms this
   * listener before that click can be swallowed. */
  function swallowNextCanvasClick(afterMouseUp = false) {
    cancelPendingClickSwallow?.();
    const controller = new AbortController();
    const cancel = () => {
      controller.abort();
      if (cancelPendingClickSwallow === cancel) cancelPendingClickSwallow = null;
    };
    cancelPendingClickSwallow = cancel;
    window.addEventListener('click', (ev) => {
      // Keyboard activation, label forwarding and element.click() have no
      // mouse sequence and must never be consumed by drag cleanup.
      if (ev.detail === 0) return;
      if (ev.target?.closest?.('.panel-surface, .canvas-viewport')) {
        ev.stopPropagation();
        ev.preventDefault();
      }
      cancel();
    }, { capture: true, signal: controller.signal });
    window.addEventListener('mousedown', cancel, { capture: true, once: true, signal: controller.signal });
    if (afterMouseUp) setTimeout(cancel, 0);
    else window.addEventListener('mouseup', () => setTimeout(cancel, 0), {
      capture: true,
      once: true,
      signal: controller.signal,
    });
  }

  // --- Resize state ---
  let isResizing = $state(false);
  let resizeHandle = $state('');
  let resizeStartMouse = $state({ x: 0, y: 0 });
  let resizeStartRect = $state({ x: 0, y: 0, w: 0, h: 0 });

  // --- Transient position/size during drag/resize ---
  let transientX = $state(null);
  let transientY = $state(null);
  let transientW = $state(null);
  let transientH = $state(null);

  function cancelEditorGesture() {
    const hadGesture = isDragging || isResizing || isRotating;
    if (typeof window !== 'undefined') {
      window.removeEventListener('mousemove', handleDragMove);
      window.removeEventListener('mouseup', handleDragEnd);
      window.removeEventListener('blur', handleDragEnd);
      window.removeEventListener('keydown', handleDragSpaceKey);
      window.removeEventListener('keyup', handleDragSpaceKey);
      window.removeEventListener('mousemove', handleResizeMove);
      window.removeEventListener('mouseup', handleResizeEnd);
      window.removeEventListener('blur', handleResizeEnd);
      window.removeEventListener('mousemove', handleRotateMove);
      window.removeEventListener('mouseup', handleRotateEnd);
      window.removeEventListener('blur', handleRotateEnd);
    }
    cancelPendingClickSwallow?.();
    if (hadGesture) {
      if (isDragging) {
        containerDropTargetId.set(null);
        multiDragDelta.set({ x: 0, y: 0, active: false, followers: null });
      }
      clearActivePanelSnapGuides();
    }
    isDragging = false;
    dragEngaged = false;
    dragSpaceHeld = false;
    dragFollowers = null;
    isResizing = false;
    isRotating = false;
    transientX = null;
    transientY = null;
    transientW = null;
    transientH = null;
    transientRotation = null;
    dropCandidates = null;
    snapGuides = [];
    distanceLabels = [];
  }

  onDestroy(cancelEditorGesture);

  // CARRIED, not moved. Ctrl+A selects containers together with everything inside them, so a
  // nested child is routinely selected at the same time as the container it lives in. The
  // container translates and the DOM nesting takes the child with it — applying the broadcast
  // delta here as well moved the child TWICE, sliding it out of its own container by exactly the
  // distance the container travelled. The commit had the same double (handleDragEnd), so letting
  // go did not put it back.
  let carriedByAncestor = $derived(isSelected && hasSelectedAncestor(parentChainIds, $selectedComponentIds));

  // During multi-drag, non-dragged selected components offset by the shared delta, and so do the
  // Labels attached to what is dragged (utils/attachedLabels.js), selected or not.
  // A locked control does not follow: the commit leaves it where it is (canvasDragFrame.js
  // multiDragPatches, rule 3), and following on screen would only make it jump back on release.
  let followsDrag = $derived($multiDragDelta.active && !!$multiDragDelta.followers?.has(core?.id));
  let followsMultiDrag = $derived(!isDragging && !isLocked && ((isSelected && !carriedByAncestor) || followsDrag) && $multiDragDelta.active);
  let multiDragOffsetX = $derived(followsMultiDrag ? $multiDragDelta.x : 0);
  let multiDragOffsetY = $derived(followsMultiDrag ? $multiDragDelta.y : 0);
  // ...and when the pointer has hold of the carried child itself, its own transient position is
  // the same double from the other end: the ancestor is already moving it. Falling back to the
  // stored Transform lets the container's translation be the only thing that moves it on screen,
  // which is what the commit will write.
  let dragMovesSelf = $derived(!(carriedByAncestor && $multiDragDelta.active));
  let deviceDropCompatibility = $derived($deviceParameterDrag?.parameter
    ? getBindingCompatibility(sourceControl, $deviceParameterDrag.parameter)
    : null
  );
  let deviceDropStatus = $derived(
    !editorInteractionEnabled || panelLocked || isEditorLocked || !$deviceParameterDrag
      ? ''
      : deviceDropCompatibility?.status === 'compatible'
        ? 'compatible'
        : deviceDropCompatibility?.status === 'warning'
          ? 'warning'
          : 'incompatible'
  );

  let displayX = $derived(layoutPosition ? layoutPosition.x : (dragMovesSelf ? (transientX ?? transform?.x ?? 0) : (transform?.x ?? 0)) + multiDragOffsetX);
  let displayY = $derived(layoutPosition ? layoutPosition.y : (dragMovesSelf ? (transientY ?? transform?.y ?? 0) : (transform?.y ?? 0)) + multiDragOffsetY);
  // A section whose size comes from its contents (utils/containerFit.js). Deep, because a section
  // holding another fitted section cannot know its own size until the inner one does. The derived
  // size wins over the stored Transform on a fitted axis; a transient drag still wins over both, so
  // a half-fitted container drags on its locked axis and refuses on the other.
  let fittedSelf = $derived(fitsAnyAxis(control) ? fittedSizeDeep(control) : null);
  let displayW = $derived(transientW ?? fittedSelf?.width ?? transform?.width ?? 100);
  let displayH = $derived(transientH ?? fittedSelf?.height ?? transform?.height ?? 40);

  // --- Container children (nesting). All empty/false for non-containers, so a
  // control with no Children section renders exactly as before. ---
  let childrenSection = $derived(getSection(control, 'Children'));
  let isContainer = $derived(!!childrenSection);
  // A TAB CONTAINER SHOWS ONE PAGE. `isChildOnActivePage` was written with the component and then
  // nothing called it, so every page's children were drawn at once and the inspector's "Show this
  // page" button set a number that changed nothing on screen — a control with pages that are not
  // pages. Nothing becomes unreachable by hiding them: `childPageId` puts a child with no page, or
  // one whose page was deleted, back on page one, and the author switches pages from the same
  // button that was already there.
  let childControls = $derived(isContainer
    ? sortControlsForRender(getChildControls(control))
      .filter((child) => ownRenderer !== 'TabContainer' || isChildOnActivePage(child, renderControl ?? control))
    : []);
  // Something inside this container is selected, so its children are click targets in the editor:
  // the other half of double-click-to-drill. See stores/selectionScope.js.
  let childScopeOpen = $derived(editorInteractionEnabled && core?.id != null && $selectionScopeIds.has(core.id));
  // WHERE A CHILD'S 0,0 IS. Everything else in the app answers this with containment.contentOrigin
  // — hit-testing, controlPanelRect, the fit measurement, the scenery compiler — and that function
  // prefers paddingLeft/paddingTop over the shared `padding`. This component used the shared number
  // alone, which agreed with it only while the two were the same. The moment a per-side value
  // differed, the drawn position of every child and its MODELLED position disagreed by that
  // difference: marquee selection, alignment guides and drag-to-reparent all targeting a box that
  // is not where the child is on screen, and a scenery layer visibly sliding its contents on lock.
  // Nothing could write a per-side value before the Children editor existed, which is why it went
  // unnoticed; the same reason it had to be fixed alongside it.
  let tabPageRect = $derived(ownRenderer === 'TabContainer' ? tabGeometry(displayW, displayH, renderControl ?? control).page : null);
  let childrenPad = $derived.by(() => {
    const pad = fitSettings(control).padding;
    return tabPageRect ? {
      left: pad.left + tabPageRect.x, top: pad.top + tabPageRect.y,
      right: pad.right + displayW - tabPageRect.x - tabPageRect.w,
      bottom: pad.bottom + displayH - tabPageRect.y - tabPageRect.h,
    } : pad;
  });
  let childrenGap = $derived(Number(childrenSection?.gap ?? 0));
  // A Tab Container clips its pages by default. `clip: false` opts out, for a page that puts its own
  // controls on the tab strip beside the tabs (TabContainer.tabWidth leaves the room for them).
  let childrenClip = $derived((ownRenderer === 'TabContainer' && childrenSection?.clip !== false) || ownRenderer === 'ScrollArea' || childrenSection?.clip === true);
  let childScrollReal = $derived(ownRenderer === 'ScrollArea' ? clampScroll(
    previewSession?.scrollOffset ?? { x: control?._children?.ScrollArea?.scrollX ?? 0, y: control?._children?.ScrollArea?.scrollY ?? 0 },
    displayW, displayH, control) : { x: 0, y: 0 });
  // --- The Image's motion (utils/imageMotion.js; editor/ImageMotion.svelte) ------------------------------
  // In Preview and the plug-in only. The overlay draws a copy of the picture it can drift, develop and wipe,
  // so this one stops drawing its own under it (`.img-own`); the tilt is the box's, handed up. The Demo in
  // Preview only (`__testSignals`). An Image sends nothing.
  let imageSection = $derived(String(core?.controlType ?? '') === 'Image' ? ((resolvedControlOverride ?? control)?._children?.Image ?? null) : null);
  let { motion: imageMotion, live: imageLive } = $derived(motionDrawn('Image', imageSection, onPreviewSurface));
  let imageTilt = $state('');
  // --- The Group's and the Container's motion (utils/frameMotion.js; editor/FrameMotion.svelte) ------------
  // In Preview and the plug-in only; drawn over the frame and what it holds, never sent. The Demo in Preview
  // only (`__testSignals`).
  let frameSection = $derived(['Group', 'Container'].includes(String(core?.controlType ?? '')) ? ((resolvedControlOverride ?? control)?._children?.Frame ?? null) : null);
  let { motion: frameMotion, live: frameLive } = $derived(motionDrawn('Frame', frameSection, onPreviewSurface));
  // --- The Scroll area's motion (utils/scrollMotion.js; editor/ScrollMotion.svelte) ----------------------
  // In Preview and the plug-in only. Where the content is DRAWN while it glides, springs back or a Demo
  // browses it is handed up from the overlay (`scrollDrawn`) and the children and the thumb are placed there;
  // the session's position, the hand's or a binding's, is never written by it, so nothing is sent. The fade at
  // an edge with more past it is a mask on the clip (`scrollFade`). The Demo in Preview only (`__testSignals`).
  let scrollSection = $derived(ownRenderer === 'ScrollArea' ? ((resolvedControlOverride ?? control)?._children?.ScrollArea ?? null) : null);
  let { motion: scrollMotion, live: scrollLive } = $derived(motionDrawn('ScrollArea', scrollSection, onPreviewSurface));
  let scrollDrawn = $state(null);
  let scrollFade = $state('');
  let childScroll = $derived(scrollLive && scrollDrawn ? scrollDrawn : childScrollReal);
  let scrollViewport = $derived(ownRenderer === 'ScrollArea' ? scrollGeometry(displayW, displayH, control).viewport : null);
  // The container's own corner radius, so a clip follows the curve rather than the border box.
  // Clamped to half the shorter side exactly as boxElement clamps it, so the two never disagree.
  let childrenClipRadius = $derived(Math.min(
    Number(getSection(control, 'Background')?._children?.Corners?.radius ?? 0) || 0,
    Math.min(displayW, displayH) / 2,
  ));
  let childrenLayoutMode = $derived(String(childrenSection?.layout ?? 'none'));
  let childFlowPositions = $derived(
    childrenLayoutMode !== 'none' && childControls.length
      // The row width a flow layout wraps at is the CONTENT width, so it comes off the same
      // per-side padding rather than doubling the shared one.
      ? computeFlowLayout(childControls, displayW - childrenPad.left - childrenPad.right, childrenGap, 0)
      : null
  );
  // Anchored children, resolved against this container's CONTENT box. A child cannot do this
  // itself — it has no way to ask its parent how wide the parent turned out to be, especially when
  // the parent's width is derived from the children. So the parent places them, through the same
  // `layoutPosition` prop flow layout already uses.
  let childAnchoredPositions = $derived.by(() => {
    if (!childControls.length) return null;
    return anchoredPositions(childControls,
      displayW - childrenPad.left - childrenPad.right,
      displayH - childrenPad.top - childrenPad.bottom);
  });
  // Flow layout wins where both apply: it is an explicit "the container places everything" mode,
  // and an anchor inside it would be a control opting out of the layout it was put in.
  let childPositions = $derived(childFlowPositions ?? childAnchoredPositions);

  // --- Scenery inside a container ---
  // The surface folds a panel's inert controls — captions, frames — into one frozen ground
  // (utils/sceneryRenderPlan.js), but only at the top level. A panel built from real sections puts
  // almost all of them inside containers, where that fold never looked: the GAIA's baked ground went
  // from 107 controls to 1 when its sections became containers. So a container folds its own
  // children the same way, with the same rule, into a ground of its own. It has to be its own: the
  // section's frame is this container's background, and a panel-level ground is drawn below every
  // live control on the layer — the frame would cover the captions printed on it.
  //
  // Same switch as the surface: the editor's preference on the editing canvas, always in preview,
  // where this control is not editable.
  let foldChildren = $derived(childControls.length > 1 && (editorInteractionEnabled ? $foldSceneryInEditor : true));
  let childFold = $derived.by(() => {
    if (!foldChildren) return null;
    // Anything the container itself places (flow layout, anchors) stays live: the ground draws a
    // control where its own Transform says, and for these that is not where it is drawn. Anything a
    // script has written to stays live too, as it does at the top level.
    const stayLive = new Set($scriptTouchedControlIds);
    for (const child of childControls) {
      const id = child?._children?.Core?.id;
      if (id != null && childPositions?.get(id)) stayLive.add(String(id));
    }
    // And anything a scene moves or listens to, which covers everywhere the scene takes it, as at the
    // top level (PanelPreviewSurface's neverFold): folded, a child a scene moved never moved, and a
    // container's rain stood still in the sky (Storm, 2026-12-03).
    const scenes = (typeof contextPanel === 'function' ? contextPanel() : null)?.animationScenes;
    for (const id of sceneControlIds(scenes)) stayLive.add(id);
    const plan = planSceneryFold(childControls, stayLive, sceneMoveReach(scenes));
    return plan.ground.length ? plan : null;
  });
  // A selected folded child is drawn live over its own ground — handles and a drag need a real
  // control — with whatever it would otherwise cover, exactly as PanelSurface does for its grounds.
  let childHold = $derived(childFold && editorInteractionEnabled
    ? sceneryHoldSet(childFold.ground, (child) => $selectedComponentIds.has(child?._children?.Core?.id))
    : null);
  // What is mounted as components, in paint order: the held copies first (directly above the
  // ground), then everything live, which the fold guarantees nothing folded is on top of.
  let childLiveControls = $derived(childFold ? [...(childHold?.held ?? []), ...childFold.live] : childControls);
  let childParentOffset = $derived({
    x: parentOffset.x + displayX + childrenPad.left - childScroll.x,
    y: parentOffset.y + displayY + childrenPad.top - childScroll.y,
  });
  let childParentChainIds = $derived([...parentChainIds, core?.id].filter(Boolean));
  // The frame this container's children live in: their (0,0) is its content origin, so the bounds
  // they snap and measure against are the CONTENT box, not the container's border box. Handed down
  // as `frameSize` — the same role the panel's own size plays for a top-level control.
  let childFrameSize = $derived({
    width: Math.max(0, displayW - childrenPad.left - childrenPad.right),
    height: Math.max(0, displayH - childrenPad.top - childrenPad.bottom),
  });
  let myGridSection = $derived(getSection(control, 'Grid') ?? null);
  // This container is highlighted as the live drop target during a canvas drag.
  let isDropTargetHighlighted = $derived(editorInteractionEnabled && core?.id != null && $containerDropTargetId === core.id);

  const MIN_SIZE = 10;

  // --- Snap to grid helper (accounts for grid origin offset) ---
  const snapToGridX = (val) => snapToGrid ? snapToGridAxis(val, gridSize, gridOriginX) : val;
  const snapToGridY = (val) => snapToGrid ? snapToGridAxis(val, gridSize, gridOriginY) : val;

  // --- Snap guides & distance labels ---
  let snapGuides = $state.raw([]);
  let distanceLabels = $state.raw([]); // { axis, dist, x, y, length }

  // MY COORDINATE FRAME. Everything below this line does rect math in the space this control's
  // own x/y is expressed in — its siblings and the box they sit in — never in panel space. For a
  // top-level control the two are the same thing and none of this changes anything; for a nested
  // one they differ by `parentOffset`, and mixing them is what made snapping inside a container
  // snap to nowhere and its distance labels read as fiction. utils/canvasDragFrame.js carries the
  // reasoning; the short version is that a frame is cheaper and less error-prone than converting
  // every sibling into panel space sixty times a second.
  let mySiblings = $derived(frameControls ?? allControls);
  let myFrameSize = $derived(frameSize ?? { width: panelWidth, height: panelHeight });
  // Ruler guides are stored in panel space because that is where the rulers draw them, so they are
  // the one input that has to be brought INTO the frame rather than being there already.
  let myFrameGuides = $derived(framedGuides($guides, parentOffset));
  // The tree the drag commit resolves selection roots and sibling transforms against.
  // `panelControls` is the real thing; the fallback is for the handful of callers that render a
  // CanvasControl with a flat list and no tree (a flat list IS a tree with no children, so the
  // answers are identical for them).
  let dragTree = $derived(panelControls?.length ? panelControls : allControls);
  // THE LAST id in the chain, not the first. `parentChainIds` is built outermost-first
  // (`[...parentChainIds, core.id]`), so index 0 is the TOP of the chain — at depth 1 that happens
  // to be the immediate parent, which is why reading [0] survived until containers could hold
  // containers. At depth 2 it named the grandparent, and a drag that never left its own container
  // looked to the drop logic like a reparent out of the one above it.
  let myParentId = $derived(parentChainIds.length ? parentChainIds[parentChainIds.length - 1] : null);

  // Thin wrappers around the pure snap utils so the drag/resize handlers
  // stay readable. findAlignmentSnap uses my frame's controls + ruler guides;
  // computeDistances additionally filters out co-selected siblings and
  // only runs for the dragged (key-object) component.
  function alignSnap(x, y, w, h, edges = null) {
    const align = findAlignmentSnap(
      { x, y, w, h }, core?.id, mySiblings, myFrameGuides, getSection,
      myFrameSize,
      // 5 screen px of stickiness at every zoom level.
      5 / (scale || 1),
      edges,
    );
    // Publish the live guides so the panel rulers can mirror them (parity with
    // the component editor). Cleared on drag/resize end. The rulers are panel-space,
    // so this is the boundary where the frame is left behind.
    setActivePanelSnapGuides(toPanelGuides(align.guides, parentOffset));
    return align;
  }

  function distancesFor(x, y, w, h) {
    const ids = get(selectedComponentIds);
    // Only the dragged component should show distances
    if (ids.size > 1 && !isKeyObject && $keyObjectId !== core?.id) return [];
    return computeDistances(
      { x, y, w, h },
      core?.id,
      ids,
      mySiblings,
      myFrameSize,
      getSection,
    );
  }

  // The selection overlay positions guides and labels by subtracting a PANEL-space offset
  // (`overlayOffsetX`), so both cross back out of the frame on the way to it. A no-op at top level.
  function publishMeasurements(align, labels) {
    snapGuides = toPanelGuides(align.guides, parentOffset);
    distanceLabels = toPanelDistances(labels, parentOffset);
  }

  // --- Double-click: drill into containers, edit text in place ---
  // The Figma model: double-clicking a container selects the child under the
  // pointer (one level per double-click); double-clicking a text-bearing
  // control edits its text right on the canvas. A selected child becomes
  // directly interactive (see the .children-origin .selected CSS rule), so
  // after drilling it can be dragged and resized without a properties trip.
  let inlineTextEditing = $state(false);
  let inlineTextValue = $state('');

  function startInlineTextEdit() {
    const txt = getSection(control, 'Text');
    if (!txt || !core?.id) return false;
    inlineTextValue = String(txt.content ?? '');
    inlineTextEditing = true;
    return true;
  }

  function commitInlineTextEdit() {
    if (!inlineTextEditing) return;
    inlineTextEditing = false;
    const txt = getSection(control, 'Text');
    if (String(txt?.content ?? '') !== inlineTextValue) {
      updateControlProperty(core.id, 'Text.content', inlineTextValue);
      pushSnapshot();   // one text edit, one undo step
    }
  }

  function handleInlineTextKey(e) {
    e.stopPropagation();
    if (e.key === 'Enter' && !e.shiftKey) {
      e.preventDefault();
      commitInlineTextEdit();
    } else if (e.key === 'Escape') {
      e.preventDefault();
      inlineTextEditing = false;   // discard
    }
  }

  /**
   * The child of `container` under a panel-space point, or null.
   *
   * Only the children that are DRAWN: a Tab Container shows one page, and its other pages' children
   * sit at the same coordinates — the GAIA envelopes put the graph exactly where the faders are — so
   * hit-testing all of them picked controls nobody could see.
   */
  function childAt(container, px, py) {
    const id = container?._children?.Core?.id;
    if (id == null) return null;
    const local = panelToLocalPoint(panelControls, id, px, py);
    const tabs = container._children?.TabContainer;
    const drawn = getChildControls(container).filter((child) => !tabs || isChildOnActivePage(child, container));
    return sortControlsForHitTest(drawn).find((candidate) => {
      const t = candidate._children?.Transform;
      return t && local.x >= t.x && local.x <= t.x + t.width && local.y >= t.y && local.y <= t.y + t.height;
    }) ?? null;
  }

  function drillIntoChildAt(px, py) {
    const childId = childAt(sourceControl ?? control, px, py)?._children?.Core?.id;
    if (!childId) return false;
    selectComponent(childId, false);
    return true;
  }

  /** The innermost control under a panel-space point, starting inside this one; null if none. */
  function deepestChildAt(px, py) {
    let found = null;
    for (let next = childAt(sourceControl ?? control, px, py); next; next = childAt(next, px, py)) found = next;
    return found?._children?.Core?.id ?? null;
  }

  function handleDoubleClick(e) {
    if (!editorInteractionEnabled || isEditorLocked || inlineTextEditing) return;
    e.stopPropagation();
    if (childControls.length) {
      const p = surfacePointFromClient(e.clientX, e.clientY);
      if (p && drillIntoChildAt(p.x, p.y)) return;
    }
    startInlineTextEdit();
  }

  // --- Click to select ---
  function handleMouseDown(e) {
    if (e.button !== 0) return;
    e.stopPropagation();

    // Selecting a control ends any guide selection — a stale selected guide
    // used to hijack the next Delete press away from the controls.
    selectedGuide.set(null);

    // Alt+click selects the innermost control under the pointer, however deep, instead of drilling
    // in one double-click per level. Only when there IS something deeper: on a leaf, Alt falls
    // through to the ordinary press, so Alt+drag-duplicate keeps working on whatever is selected.
    if (e.altKey && !e.ctrlKey && !e.metaKey && !e.shiftKey && childControls.length) {
      const p = surfacePointFromClient(e.clientX, e.clientY);
      const deepest = p ? deepestChildAt(p.x, p.y) : null;
      if (deepest) {
        selectComponent(deepest, false);
        swallowNextCanvasClick();
        return;
      }
    }

    // Shift+click is the industry-standard extend gesture; Ctrl/Cmd+click
    // does the same for muscle memory from file managers.
    const multiKey = e.ctrlKey || e.metaKey || e.shiftKey;
    if (multiKey) {
      // Toggle this component in/out of selection
      selectComponent(core?.id, true);
    } else if (!isSelected) {
      // Normal click on unselected: replace selection with just this one
      selectComponent(core?.id, false);
    }
    // Normal click on already-selected: keep current selection (enables multi-drag)

    if (isEditorLocked || isResizing) {
      // Swallow the click only if it lands on the canvas (prevents deselect)
      swallowNextCanvasClick();
      return;
    }

    // Start drag
    cancelEditorGesture();
    isDragging = true;
    dragEngaged = false;
    dragSpaceHeld = false;
    // The document and the selection are fixed for the length of the gesture, so the drop targets
    // are worked out here rather than on every move. Cleared in handleDragEnd.
    dropCandidates = buildDropCandidates();
    dragFollowers = null;
    dragStartMouse = { x: e.clientX, y: e.clientY };
    dragStartPos = { x: transform?.x ?? 0, y: transform?.y ?? 0 };
    transientX = dragStartPos.x;
    transientY = dragStartPos.y;
    onDragStart?.();

    window.addEventListener('mousemove', handleDragMove);
    window.addEventListener('mouseup', handleDragEnd);
    window.addEventListener('blur', handleDragEnd);
    window.addEventListener('keydown', handleDragSpaceKey);
    window.addEventListener('keyup', handleDragSpaceKey);
  }

  function parseDeviceParameterDrag(event) {
    const raw = event.dataTransfer?.getData('application/x-conspire-device-parameter');
    if (!raw) return null;

    try {
      const payload = JSON.parse(raw);
      // Two kinds over one MIME type: a named profile parameter, or a raw CC described as the
      // 0-127 integer it is. Both carry `parameter`, so everything downstream that only asks about
      // compatibility — the accept check, the drag highlight — needs no branch.
      const known = payload?.kind === 'conspire.deviceParameter' || payload?.kind === 'conspire.midiControl';
      if (!known || !payload?.parameter?.id) return null;
      return payload;
    } catch {
      return null;
    }
  }

  function canAcceptDeviceParameterDrop(payload) {
    if (!editorInteractionEnabled || panelLocked || isEditorLocked || !core?.id) return false;
    const compatibility = getBindingCompatibility(sourceControl, payload?.parameter);
    return compatibility.status !== 'incompatible' && !!compatibility.port;
  }

  function handleDeviceParameterDragOver(event) {
    const types = Array.from(event.dataTransfer?.types ?? []);
    if (!types.includes('application/x-conspire-device-parameter')) return;

    if (editorInteractionEnabled && !panelLocked && !isEditorLocked && !!core?.id) {
      event.preventDefault();
      event.dataTransfer.dropEffect = 'copy';
    } else {
      event.dataTransfer.dropEffect = 'none';
    }
  }

  function handleDeviceParameterDrop(event) {
    const payload = parseDeviceParameterDrag(event);
    if (!payload || !canAcceptDeviceParameterDrop(payload)) return;

    event.preventDefault();
    event.stopPropagation();
    bindDroppedDeviceParameter(payload);
  }

  function bindDroppedDeviceParameter(payload) {
    const parameter = payload.parameter;
    const compatibility = getBindingCompatibility(sourceControl, parameter);
    if (!compatibility.port) return;

    selectComponent(core.id, false);

    const deviceBindings = getSection(sourceControl, 'DeviceBindings');
    const existing = deviceBindings?.bindings;
    const nextBindings = Array.isArray(existing) ? [...existing] : [];
    const bindingIndex = nextBindings.findIndex((binding) => binding.port === compatibility.port.id);
    // A raw CC binds to the MESSAGE; there is no profile parameter to name, no metadata to adopt
    // and no required profile to record, because the whole point is that the profile does not
    // describe this controller.
    const rawControl = payload.kind === 'conspire.midiControl';
    const nextBinding = rawControl
      ? midiControlBindingFrom({
        message: payload.message,
        controller: payload.controller,
        parameterMsb: payload.parameterMsb,
        parameterLsb: payload.parameterLsb,
        valueResolution: payload.valueResolution,
        port: compatibility.port.id,
        deviceRole: payload.deviceRole || DEFAULT_DEVICE_ROLE,
      })
      : {
        kind: 'deviceParameter',
        port: compatibility.port.id,
        deviceRole: payload.deviceRole || DEFAULT_DEVICE_ROLE,
        parameterId: parameter.id,
        parameterType: parameter.type,
        adoptMetadata: true,
        // Not a dry run. This was true, and dropping a parameter onto a fader then produced a
        // binding that compiled its message, showed it in the monitor and never sent it — so the
        // gesture looked like it worked and the fader did nothing. Dry run is a real mode with a
        // toggle in the properties panel; it is not what someone means by dragging.
        dryRun: false,
        feedback: {
          receiveUpdates: true,
          ignoreOwnEchoes: true,
          echoWindowMs: 250,
        },
      };
    if (!nextBinding) return;

    if (bindingIndex >= 0) nextBindings[bindingIndex] = nextBinding;
    else nextBindings.push(nextBinding);

    if (deviceBindings) {
      updateControlProperty(core.id, 'DeviceBindings.bindings', nextBindings);
    } else {
      updateControlProperty(core.id, 'DeviceBindings', {
        _type: 'DeviceBindings',
        enabled: true,
        debug: false,
        bindings: nextBindings,
      });
    }

    if (rawControl) return;
    adoptParameterMetadata(core.id, core.controlType, parameter);
    persistDroppedPanelDeviceReference(payload);
  }

  function persistDroppedPanelDeviceReference(payload) {
    const panel = get(activePanel);
    const parameter = payload?.parameter;
    if (!panel?.id || !parameter?.id || !payload?.profileId) return;

    const role = payload.deviceRole || DEFAULT_DEVICE_ROLE;
    const requiredProfiles = Array.isArray(panel.requiredProfiles) ? [...panel.requiredProfiles] : [];
    const existingIndex = requiredProfiles.findIndex((entry) => entry?.role === role);
    const requiredProfile = {
      role,
      profileId: payload.profileId,
      version: '*',
    };

    if (existingIndex >= 0) requiredProfiles[existingIndex] = requiredProfile;
    else requiredProfiles.push(requiredProfile);

    const snapshotKey = `${role}.${parameter.id}`;
    const parameterSnapshots = {
      ...(panel.parameterSnapshots ?? {}),
      [snapshotKey]: {
        id: parameter.id,
        name: parameter.name ?? parameter.id,
        type: parameter.type ?? '',
        group: parameter.group ?? '',
        range: parameter.range ?? null,
        choices: Array.isArray(parameter.choices)
          ? parameter.choices.map((choice) => ({
            id: choice.id,
            label: choice.label,
            value: choice.value,
          }))
          : undefined,
        display: parameter.display ?? null,
      },
    };

    updatePanel(panel.id, {
      requiredProfiles,
      parameterSnapshots,
    });
  }

  // Map a mouse client point to panel-surface coordinates (accounts for scale).
  function surfacePointFromClient(clientX, clientY) {
    const surface = rootElement?.closest?.('.panel-surface');
    if (!surface) return null;
    const rect = surface.getBoundingClientRect();
    return { x: (clientX - rect.left) / scale, y: (clientY - rect.top) / scale };
  }

  // The container currently under the pointer that this drag could drop into —
  // deepest container whose panel-space AABB contains the point, excluding the
  // dragged subtree(s) and any locked/hidden container (or one under one).
  /**
   * The containers this drag could drop into, as flat rects — computed ONCE per gesture.
   *
   * Everything here is a property of the document and the selection, and a drag changes neither:
   * the move handler only writes transientX/transientY, and the document is not patched until
   * mouseup. Only the pointer moves, and the pointer is the query, not the data.
   *
   * It used to be rebuilt on every mousemove: buildControlIndex over the whole tree,
   * flatControlsWithPanelRects shallow-copying all 413 controls with a fresh Transform each, and
   * a getAncestorIds walk per candidate. Roughly twelve hundred objects allocated per mouse move,
   * sixty times a second — which is most of the garbage collector time in a drag profile, and it
   * bought an answer that could not have changed since the drag began.
   */
  function buildDropCandidates() {
    const ids = get(selectedComponentIds);
    const movingRoots = ids.size > 1 && ids.has(core?.id) ? selectionRoots(panelControls, ids) : [core?.id];
    const excluded = new Set();
    for (const rootId of movingRoots) {
      const rootControl = findControlById(panelControls, rootId);
      if (rootControl) for (const subId of collectSubtreeIds(rootControl)) excluded.add(subId);
    }

    const index = buildControlIndex(panelControls);
    const candidates = [];
    // Every container in the tree, in panel space, so a component can be dropped into a nested
    // container and not just a top-level one.
    for (const entry of flatControlsWithPanelRects(panelControls)) {
      const entryCore = entry._children?.Core;
      const entryTransform = entry._children?.Transform;
      if (!entryCore?.id || !entryTransform || !entry._children?.Children) continue;
      if (excluded.has(entryCore.id)) continue;
      if (entryCore.locked === true || entryCore.visible === false) continue;
      if (getAncestorIds(panelControls, entryCore.id).some((ancestorId) => {
        const ancestorCore = index.get(ancestorId)?.control?._children?.Core;
        return ancestorCore?.locked === true || ancestorCore?.visible === false;
      })) continue;
      candidates.push({
        id: entryCore.id,
        depth: index.get(entryCore.id)?.depth ?? 0,
        x: entryTransform.x,
        y: entryTransform.y,
        right: entryTransform.x + entryTransform.width,
        bottom: entryTransform.y + entryTransform.height,
      });
    }
    return candidates;
  }

  // Held for the length of one gesture; null whenever no gesture is in flight.
  let dropCandidates = null;
  // The Labels attached to what this drag moves and that are not selected (utils/attachedLabels.js):
  // null until the gesture's first move, then fixed for its length.
  let dragFollowers = null;

  function dropCandidateAt(panelX, panelY) {
    const candidates = dropCandidates ?? buildDropCandidates();
    let best = null;
    for (const entry of candidates) {
      if (panelX < entry.x || panelX > entry.right) continue;
      if (panelY < entry.y || panelY > entry.bottom) continue;
      if (!best || entry.depth >= best.depth) best = entry;
    }
    return best?.id ?? null;
  }

  function handleDragMove(e) {
    if (!isDragging) return;
    if (!dragEngaged) {
      const screenDist = Math.hypot(e.clientX - dragStartMouse.x, e.clientY - dragStartMouse.y);
      if (screenDist < DRAG_ENGAGE_SCREEN_PX) return;
      dragEngaged = true;
    }
    let dx = (e.clientX - dragStartMouse.x) / scale;
    let dy = (e.clientY - dragStartMouse.y) / scale;

    // Shift constrains the move to the dominant axis.
    if (e.shiftKey) {
      if (Math.abs(dx) >= Math.abs(dy)) dy = 0;
      else dx = 0;
    }

    let newX = dragStartPos.x + dx;
    let newY = dragStartPos.y + dy;

    // Holding Ctrl/Cmd suspends every snap for the duration — the only way
    // to place something 2px off a neighbour's edge without a settings trip.
    const snapSuspended = e.ctrlKey || e.metaKey;

    // Grid snap first
    if (!snapSuspended && snapToGrid && gridSize > 0) {
      newX = snapToGridX(newX);
      newY = snapToGridY(newY);
    }

    // Alignment snap overrides grid when within threshold
    // A rotated control lines up by its rotated footprint — what is on screen (utils/canvasSnapping.js).
    const align = snapSuspended
      ? { x: newX, y: newY, guides: [] }
      : snapMovingRect({ x: newX, y: newY, w: displayW, h: displayH }, transform?.rotation, (box) => alignSnap(box.x, box.y, box.w, box.h));
    if (snapSuspended) setActivePanelSnapGuides([]);
    transientX = Math.round(align.x);
    transientY = Math.round(align.y);
    publishMeasurements(align, $showDistances ? distancesFor(transientX, transientY, displayW, displayH) : []);

    // Broadcast delta for other selected components to follow, and for the Labels attached to what
    // moves (worked out once a gesture, at its first move).
    const ids = get(selectedComponentIds);
    if (dragFollowers === null) {
      dragFollowers = attachedFollowers(panelControls, ids.size > 1 && ids.has(core?.id) ? ids : [core?.id]);
    }
    if (ids.size > 1 || dragFollowers.size) {
      multiDragDelta.set({ x: transientX - dragStartPos.x, y: transientY - dragStartPos.y, active: true, followers: dragFollowers });
    }

    // Highlight the container under the pointer as the drop target
    // (holding Space keeps the current parent). A control being CARRIED by a selected ancestor is
    // not the thing that moved and cannot reparent itself — see the same guard in handleDragEnd.
    const currentParentId = myParentId;
    const surfacePoint = surfacePointFromClient(e.clientX, e.clientY);
    const canReparent = !dragSpaceHeld && !(ids.size > 1 && hasSelectedAncestor(parentChainIds, ids));
    const target = (canReparent && surfacePoint) ? dropCandidateAt(surfacePoint.x, surfacePoint.y) : currentParentId;
    containerDropTargetId.set(target !== currentParentId ? target : null);
  }

  function handleDragEnd(e) {
    if (!isDragging) return;
    window.removeEventListener('mousemove', handleDragMove);
    window.removeEventListener('mouseup', handleDragEnd);
    window.removeEventListener('blur', handleDragEnd);
    window.removeEventListener('keydown', handleDragSpaceKey);
    window.removeEventListener('keyup', handleDragSpaceKey);
    containerDropTargetId.set(null);

    const dx = transientX - dragStartPos.x;
    const dy = transientY - dragStartPos.y;
    const moved = dx !== 0 || dy !== 0;
    const ids = get(selectedComponentIds);
    const isMultiDrag = ids.size > 1 && ids.has(core?.id);

    // Alt held at drop: leave a copy of the moved controls where the gesture
    // started — Alt+drag-duplicate, done before the originals move so the
    // clones inherit the start positions.
    if (moved && e?.altKey === true) {
      duplicateControlsInPlace(isMultiDrag ? ids : [core?.id]);
    }

    // Where did the drag end — over which container (or top level)?
    //
    // Not asked at all when a selected ancestor is carrying this control. The moving root is the
    // ancestor, the pointer is inside it, and buildDropCandidates excludes a moving root's whole
    // subtree — so the answer would be "somewhere outside the container you are still inside", and
    // a Ctrl+A drag of one nested child would tear its container out of its parent.
    const carriedNow = isMultiDrag && hasSelectedAncestor(parentChainIds, ids);
    const currentParentId = myParentId;
    let targetParentId = currentParentId;
    if (moved && !dragSpaceHeld && !carriedNow) {
      const surfacePoint = Number.isFinite(e?.clientX) && Number.isFinite(e?.clientY)
        ? surfacePointFromClient(e.clientX, e.clientY)
        : null;
      if (surfacePoint) targetParentId = dropCandidateAt(surfacePoint.x, surfacePoint.y);
    }

    if (moved && targetParentId !== currentParentId) {
      // Structural move: reparent the selection roots into the target container
      // (or to top level when null), converting positions so nothing visually jumps. The Labels
      // attached to them go along (utils/attachedLabels.js).
      const roots = [...(isMultiDrag ? selectionRoots(panelControls, ids) : [core?.id]), ...(dragFollowers ?? [])];
      const entries = [];
      for (const rootId of roots) {
        if (rootId == null) continue;
        // A locked control stays where it is, here as in multiDragPatches (its rule 3).
        if (rootId !== core?.id && findControlById(panelControls, rootId)?._children?.Core?.locked === true) continue;
        let panelX, panelY;
        if (rootId === core?.id) {
          panelX = transientX + parentOffset.x;
          panelY = transientY + parentOffset.y;
        } else {
          const rect = controlPanelRect(panelControls, rootId);
          if (!rect) continue;
          panelX = rect.x + dx;
          panelY = rect.y + dy;
        }
        const local = panelToLocalPoint(panelControls, targetParentId, panelX, panelY);
        entries.push({ id: rootId, x: local.x, y: local.y });
      }
      if (entries.length) reparentControls(entries, targetParentId);
    } else if (moved) {
      // What moves, and by how much. This used to walk `allControls` — the panel's TOP-LEVEL list
      // — which got two different things wrong at once: a co-selected sibling nested in a
      // container was never in that list, so it followed the drag on screen and snapped back the
      // instant you let go; and a child selected alongside its container (Ctrl+A does exactly
      // that) WAS in the list at top level and got the delta a second time on top of the
      // translation its container had already given it. multiDragPatches answers both from the
      // selection ROOTS over the whole tree — see utils/canvasDragFrame.js.
      const patches = multiDragPatches({
        tree: dragTree,
        selectedIds: ids,
        draggedId: core?.id ?? null,
        draggedAncestorIds: parentChainIds,
        dx,
        dy,
        draggedX: transientX,
        draggedY: transientY,
        multi: isMultiDrag,
        getSection,
      });

      if (patches.size > 0) {
        applyControlPatchesById(patches);
      }
    }

    // Alt+click, not a drag: the control together with the Labels attached to it, or a Label together
    // with its control and that control's other Labels (utils/attachedLabels.js).
    if (!moved && e?.altKey === true && !e.ctrlKey && !e.metaKey && !e.shiftKey && core?.id) {
      const owner = core.attachedTo && findControlById(panelControls, core.attachedTo) ? core.attachedTo : core.id;
      const group = withAttached(panelControls, [owner]);
      if (group.size > 1) selectedComponentIds.set(group);
    }

    // Clear multi-drag delta
    multiDragDelta.set({ x: 0, y: 0, active: false, followers: null });
    dragFollowers = null;

    // One gesture = one undo step, committed at the boundary instead of
    // letting the 400ms debounce merge it with whatever comes next.
    if (moved) pushSnapshot();

    isDragging = false;
    dragEngaged = false;
    dropCandidates = null;
    transientX = null;
    transientY = null;
    snapGuides = [];
    distanceLabels = [];
    clearActivePanelSnapGuides();
    onDragEnd?.();
    // Swallow the click only if it lands on the canvas (prevents deselect),
    // but let clicks on menus/toolbar pass through
    if (e?.type === 'mouseup') swallowNextCanvasClick(true);
  }

  // --- Resize ---
  function handleResizeStart(handle, e) {
    if (isEditorLocked) return;
    e.stopPropagation();
    e.preventDefault();

    cancelEditorGesture();
    isResizing = true;
    resizeHandle = handle;
    resizeStartMouse = { x: e.clientX, y: e.clientY };
    resizeStartRect = {
      x: transform?.x ?? 0,
      y: transform?.y ?? 0,
      w: transform?.width ?? 100,
      h: transform?.height ?? 40,
    };
    transientX = resizeStartRect.x;
    transientY = resizeStartRect.y;
    transientW = resizeStartRect.w;
    transientH = resizeStartRect.h;

    window.addEventListener('mousemove', handleResizeMove);
    window.addEventListener('mouseup', handleResizeEnd);
    window.addEventListener('blur', handleResizeEnd);
  }

  function handleResizeMove(e) {
    if (!isResizing) return;

    const dx = (e.clientX - resizeStartMouse.x) / scale;
    const dy = (e.clientY - resizeStartMouse.y) / scale;

    const rotation = Number(transform?.rotation ?? 0) % 360;
    // Alt resizes about the control's own centre instead of pinning the opposite edge — the
    // convention every design tool shares, and the same option the group box passes. Note Alt is
    // read for drag-duplicate too (handleDragEnd), but the two gestures are exclusive: you are
    // either on a handle or on the body.
    const fromCenter = e.altKey === true;
    const resizeOpts = {
      fromCenter,
      aspectLock: e.shiftKey || (transform?.aspectLock === true),
      aspectRatio: resizeStartRect.w / resizeStartRect.h,
      minW: Math.max(MIN_SIZE, transform?.minWidth || 0),
      minH: Math.max(MIN_SIZE, transform?.minHeight || 0),
      maxW: transform?.maxWidth || 0,
      maxH: transform?.maxHeight || 0,
    };

    // Rotated controls resize in their own frame (the handles are rotated
    // with the box, so the drag must be too), with the opposite point held
    // fixed on screen. Axis-aligned snapping is meaningless there, so it is
    // skipped for them.
    if (rotation) {
      const rect = computeRotatedResizedRect(resizeStartRect, resizeHandle, dx, dy, rotation, resizeOpts);
      transientX = Math.round(rect.x);
      transientY = Math.round(rect.y);
      transientW = Math.round(rect.w);
      transientH = Math.round(rect.h);
      snapGuides = [];
      setActivePanelSnapGuides([]);
      distanceLabels = [];
      return;
    }

    // Resize geometry (deltas + aspect lock + min/max clamping)
    let rect = computeResizedRect(resizeStartRect, resizeHandle, dx, dy, resizeOpts);

    // Holding Ctrl/Cmd suspends snapping during resize, matching drag. Alt suspends it too, and
    // not as a convenience: a positional snap moves x/y, which under from-centre resizing walks
    // the centre off the point the gesture is supposed to be pinning. The rotated branch above
    // already skips snapping for the same class of reason.
    const snapSuspended = e.ctrlKey || e.metaKey || fromCenter;

    // Grid snap
    if (!snapSuspended && snapToGrid) rect = snapRectToGrid(rect, gridSize, snapToGridX, snapToGridY);

    // Alignment snap overrides grid when within threshold — on the dragged edges only, changing the
    // size rather than moving the box (snapResizeRect).
    const align = snapSuspended
      ? { ...rect, guides: [] }
      : snapResizeRect(rect, resizeHandle, (box, edges) => alignSnap(box.x, box.y, box.w, box.h, edges), resizeOpts);
    if (snapSuspended) setActivePanelSnapGuides([]);
    else setActivePanelSnapGuides(toPanelGuides(align.guides, parentOffset));
    transientX = Math.round(align.x);
    transientY = Math.round(align.y);
    transientW = Math.round(align.w);
    transientH = Math.round(align.h);
    publishMeasurements(align, $showDistances ? distancesFor(transientX, transientY, transientW, transientH) : []);
  }

  function handleResizeEnd(e) {
    if (!isResizing) return;
    window.removeEventListener('mousemove', handleResizeMove);
    window.removeEventListener('mouseup', handleResizeEnd);
    window.removeEventListener('blur', handleResizeEnd);

    const changed = transientX !== resizeStartRect.x
      || transientY !== resizeStartRect.y
      || transientW !== resizeStartRect.w
      || transientH !== resizeStartRect.h;
    if (core?.id && changed) {
      applyControlPatchesById(new Map([[
        core.id,
        {
          'Transform.x': transientX,
          'Transform.y': transientY,
          'Transform.width': transientW,
          'Transform.height': transientH,
        },
      ]]));
      pushSnapshot();   // gesture boundary — one resize, one undo step
    }

    isResizing = false;
    resizeHandle = '';
    transientX = null;
    transientY = null;
    transientW = null;
    transientH = null;
    snapGuides = [];
    distanceLabels = [];
    clearActivePanelSnapGuides();
    // Swallow the click only if it lands on the canvas (prevents deselect),
    // but let clicks on menus/toolbar pass through
    if (e?.type === 'mouseup') swallowNextCanvasClick(true);
  }

  // --- Rotation ---
  let isRotating = $state(false);
  let rotateStartAngle = $state(0);
  let rotateStartRotation = $state(0);
  let transientRotation = $state(null);
  let rotateSurface = null;

  function handleRotateStart(e) {
    if (isEditorLocked) return;
    e.stopPropagation();
    e.preventDefault();

    const surface = e.target.closest('.panel-surface');
    const cx = displayX + displayW / 2;
    const cy = displayY + displayH / 2;
    const p = clientToPanelPoint(surface, e.clientX, e.clientY, scale);
    if (!p) return;

    cancelEditorGesture();
    isRotating = true;
    rotateSurface = surface;
    rotateStartRotation = transform?.rotation ?? 0;
    transientRotation = rotateStartRotation;
    rotateStartAngle = angleFromCenter(cx, cy, p.x, p.y);

    window.addEventListener('mousemove', handleRotateMove);
    window.addEventListener('mouseup', handleRotateEnd);
    window.addEventListener('blur', handleRotateEnd);
  }

  function handleRotateMove(e) {
    if (!isRotating) return;
    const cx = displayX + displayW / 2;
    const cy = displayY + displayH / 2;
    const p = clientToPanelPoint(rotateSurface, e.clientX, e.clientY, scale);
    if (!p) return;
    const currentAngle = angleFromCenter(cx, cy, p.x, p.y);
    transientRotation = computeRotation(rotateStartAngle, currentAngle, rotateStartRotation, e.shiftKey);
  }

  function handleRotateEnd(e) {
    if (!isRotating) return;
    window.removeEventListener('mousemove', handleRotateMove);
    window.removeEventListener('mouseup', handleRotateEnd);
    window.removeEventListener('blur', handleRotateEnd);

    if (core?.id && transientRotation !== rotateStartRotation) {
      updateControlProperty(core.id, 'Transform.rotation', normalizeRotation(transientRotation));
      pushSnapshot();   // gesture boundary — one rotation, one undo step
    }

    isRotating = false;
    rotateSurface = null;
    transientRotation = null;

    if (e?.type === 'mouseup') swallowNextCanvasClick(true);
  }

  // Current rotation for display (transient during rotate drag, otherwise from the resolved transform)
  let displayRotation = $derived(transientRotation ?? renderTransform?.rotation ?? transform?.rotation ?? 0);
  // Which animation plays depends on what just changed — "from hover to pressed" is a different
  // animation from "when the value changes" — and only something that remembers the frame before
  // can tell. The tracker is that memory, one per control on screen. utils/transitionSelection.js
  // has the rules; this is also where reduced motion (the preview switch or the OS setting) and
  // dragging are honoured, once, for every renderer below.
  const transitionTracker = createTransitionTracker();
  let activeTransitions = $derived(interactionRuntime
    ? transitionTracker.next(interactionRuntime, { reducedMotion: $systemReducedMotion })
    : null);
  $effect(() => {
    const fired = activeTransitions?.fired;
    if (fired?.length) noteAnimationsFired(core?.id, fired);
  });
  let rootTransitionCSS = $derived.by(() => {
    const root = activeTransitions?.rootTransitions ?? null;
    return `${rootTransitionDeclaration(root)} ${colourTransitionVar(root?.get?.('colour') ?? null)}`.trim();
  });

  // Keyframe animations, the second kind (utils/keyframeAnimation.js): a pulse, a blink, played as
  // CSS animations. They play where the control is being PREVIEWED — the panel's Preview, the
  // Animation tab's stage — and not on the design canvas, where a control that never stops moving
  // is one you cannot line up. The transport and the play requests are only listened to by a
  // control that has something to hear them with: a panel of two hundred knobs does not wake thirty
  // times a second because one lamp blinks on the beat.
  const keyframePlayer = createKeyframePlayer();
  let keyframeEntries = $derived(previewSessionOverride != null ? (interactionRuntime?.keyframes?.entries ?? []) : []);
  let needsBeats = $derived(keyframeEntries.some((entry) => entry.trigger?.type === 'beat'));
  let beatsNow = $state(null);
  $effect(() => {
    if (!needsBeats) { beatsNow = null; return undefined; }
    return transport.subscribe((state) => { beatsNow = state?.running ? state.beats : null; });
  });
  let playsNow = $state({});
  $effect(() => {
    const id = core?.id;
    if (!keyframeEntries.length || !id) return undefined;
    return animationPlays.subscribe((all) => { playsNow = all?.[id] ?? {}; });
  });
  // A choice group whose options changed (it depends on another's choice) plays what waits for that:
  // asked for here, as a script asks for a play, once each time the list is different.
  let choiceListSeen = null;
  let choiceListChanges = 0;
  let choiceListPlays = $derived.by(() => {
    if (!isRadioGroupControl || !keyframeEntries.some((entry) => entry.trigger?.type === 'optionsChange')) return null;
    const list = choiceRows(valueRows).map((row, index) => `${choiceKey(row, index)}\u0001${row?.displayText ?? ''}`).join('\u0002');
    if (choiceListSeen !== null && list !== choiceListSeen) choiceListChanges += 1;
    choiceListSeen = list;
    if (!choiceListChanges) return null;
    return Object.fromEntries(keyframeEntries.filter((entry) => entry.trigger?.type === 'optionsChange').map((entry) => [entry.name, `options:${choiceListChanges}`]));
  });
  // A meter's level is the value its animations hear (the Meter, phase 2): On change, Each step, When
  // it clips and When it crosses a level all listen to it. It has no Behavior for the runtime to read
  // a value from, so its level, as it arrives, takes the value's place in what the player is given.
  // Heard, never sent.
  // A keyboard's keys are what its note triggers hear (the Keyboard showcase): the keys it shows down,
  // played, echoed from MIDI in or its demo's, as the surface gives them. Heard, never sent.
  let keyframeRuntime = $derived.by(() => {
    if (!interactionRuntime) return interactionRuntime;
    const type = String(core?.controlType ?? '');
    if (type === 'Keyboard') {
      const held = renderControl?._children?.Keyboard?.__held ?? previewSessionOverride?.keyboardHeld ?? [];
      return { ...interactionRuntime, signals: { ...(interactionRuntime.signals ?? {}), keysHeld: [...held].map(Number).sort((a, b) => a - b) } };
    }
    if (!METER_DEVICE_TYPES.has(type)) return interactionRuntime;
    return { ...interactionRuntime, signals: { ...(interactionRuntime.signals ?? {}), ...meterLevelSignals(renderControl) } };
  });
  // A run set off again while it played, to play once more when it ends (an animation's `again:
  // 'queue'`, utils/animationFollowUps.js): the player says when, and is asked again then, since
  // nothing else need draw this control at that moment.
  let keyframeWake = $state(0);
  let playerKeyframes = $derived(keyframePlayer.next(previewSessionOverride != null ? keyframeRuntime : null,
    { reducedMotion: $systemReducedMotion, beats: beatsNow, plays: choiceListPlays ? { ...playsNow, ...choiceListPlays } : playsNow, wake: keyframeWake }));
  $effect(() => {
    const at = playerKeyframes?.wakeAt;
    if (!Number.isFinite(at)) return;
    const timer = setTimeout(() => { keyframeWake += 1; }, Math.max(1, at - performance.now()));
    return () => clearTimeout(timer);
  });
  // The Animation Designer's stage (stores/sceneStage.js): the scene it shows, posed at its playhead
  // or playing, joins this control's own animations. Anywhere else there is no stage, and nothing.
  // In Preview and the plug-in (step 5b) the surface's scene runtime gives every scene playing, each
  // running or held at its end: they all draw here, one on top of the next.
  const sceneStage = getContext(SCENE_STAGE) ?? null;
  let stageFrame = $derived(sceneStage ? $sceneStage : null);
  let stagePlaysAll = $derived(stageFrame?.plays
    ?? (stageFrame?.scene ? [{ scene: stageFrame.scene, at: stageFrame.playing ? null : stageFrame.at, phase: stageFrame.phase ?? 'a' }] : []));
  // Only the plays of scenes with a clip on this control, and the same list while they are as they
  // were: the runtime gives every play afresh each frame a hand or a value moves any scene, and
  // every control on the panel worked its scenes out again for it (Storm's 380, for its weather).
  let lastStagePlays = [];
  let stagePlays = $derived.by(() => {
    const id = core?.id;
    const own = id == null ? [] : stagePlaysAll.filter((play) => sceneTouchesControl(play.scene, id));
    const same = own.length === lastStagePlays.length && own.every((play, i) => {
      const was = lastStagePlays[i];
      return play.scene === was.scene && play.phase === was.phase && play.run === was.run && play.at === was.at && play.driven === was.driven;
    });
    if (!same) lastStagePlays = own;
    return lastStagePlays;
  });
  // Words with more than one text clip in a running scene draw the one that started last
  // (sceneModel.js): as each later clip starts, this control moves the words on to it, counted from
  // then. Its clock starts when it first sees the play, as the play's CSS animations do; a posed play
  // (the playhead, a seek, a hand) says its moment itself.
  const textStarts = new Map();
  const textSwitched = new Map();
  let textElapsed = $state({});
  const textPlayKey = (play) => `${play.scene?.id}:${play.phase ?? 'a'}`;
  $effect(() => {
    const plays = stagePlays;
    const id = core?.id;
    const timers = [];
    untrack(() => {
      const now = typeof performance !== 'undefined' ? performance.now() : Date.now();
      const passed = {};
      const seen = new Set();
      for (const play of plays) {
        if (Number.isFinite(play.at)) continue;
        const times = textSwitchTimes(play.scene, id);
        if (!times.length) continue;
        const key = textPlayKey(play);
        seen.add(key);
        if (!textStarts.has(key)) textStarts.set(key, now);
        const since = now - textStarts.get(key);
        const due = times.filter((ms) => ms <= since).at(-1);
        if (due !== undefined && textSwitched.get(key)?.[0] !== due) textSwitched.set(key, [due, since]);
        passed[key] = due === undefined ? 0 : textSwitched.get(key)[1];
        for (const ms of times) {
          if (ms <= since) continue;
          timers.push(setTimeout(() => {
            const at = (typeof performance !== 'undefined' ? performance.now() : Date.now()) - (textStarts.get(key) ?? 0);
            textSwitched.set(key, [ms, at]);
            textElapsed = { ...textElapsed, [key]: at };
          }, ms - since));
        }
      }
      for (const key of [...textStarts.keys()]) if (!seen.has(key)) { textStarts.delete(key); textSwitched.delete(key); }
      textElapsed = passed;
    });
    return () => timers.forEach((timer) => clearTimeout(timer));
  });
  let sceneKeyframes = $derived(core?.id && stagePlays.length
    ? stagePlays.reduce((drawn, play) => {
      const elapsed = Number.isFinite(play.at) ? null : (textElapsed[textPlayKey(play)] ?? 0);
      const output = sceneControlOutput(play.scene, core.id, { at: play.at, phase: play.phase, run: play.run, elapsed });
      return output ? mergeKeyframeOutputs(drawn, output) : drawn;
    }, null)
    : null);
  // What the value draws, moved by a scene's value clips (step 6, utils/valueDrawn.js): an arc's
  // `d` and a pointer's angle are attributes CSS cannot animate, so a running clip is worked out here
  // a frame at a time. A running play's clock starts when this control first sees it — when its CSS
  // animations start too — and a play started again (its phase flipped) starts it again. Posed plays
  // (the Designer's playhead, a seek, a scene a hand drives) say their moment themselves. The
  // control's own value animations come from its keyframe player, each with the moment its run began;
  // a scene's are drawn over them, as a scene's animations are.
  let ownValuePlays = $derived(core?.id && playerKeyframes?.values?.length
    ? playerKeyframes.values.map((run) => ownValuePlay(core.id, run))
    : []);
  let sceneValuePlays = $derived(core?.id && stagePlays.length
    ? stagePlays.filter((play) => play.scene?.clips?.some?.((clip) => clip.controlId === core.id && clip.target === VALUE_TARGET))
    : []);
  let valuePlays = $derived(ownValuePlays.length ? [...ownValuePlays, ...sceneValuePlays] : sceneValuePlays);
  const valueStarts = new Map();
  let valueNow = $state(0);
  let valueFrame = 0;
  const valuePlayKey = (play) => `${play.scene?.id}:${play.phase ?? 'a'}`;
  const nowMs = () => (typeof performance !== 'undefined' ? performance.now() : Date.now());
  // What it draws now, which an effect starts from and hands back to: a knob's signals, the Macro's
  // own position, a meter's place on its scale.
  let liveNormalized = $derived(liveDrawnValue(renderControl ?? control, interactionRuntime?.signals));
  let drawnValueState = $derived(valuePlays.length
    ? drawnValueFor(valuePlays, core.id, liveNormalized, {
      elapsedOf: (play) => Math.max(0, valueNow - (Number.isFinite(play.startedAt) ? play.startedAt : (valueStarts.get(valuePlayKey(play)) ?? valueNow))),
      dragging: previewSession?.dragging === true || interactionRuntime?.signals?.dragging === true,
    })
    : { value: null, running: false });
  let effectValue = $derived(drawnValueState.value);
  // A meter's ballistics (utils/meterMotion.js) move what a value effect draws too: the effect says
  // where the needle is going, the spring how it gets there, so a Self-test on a Lazy needle sweeps
  // lazily and a PPM's leaps. As it ends, the needle follows the meter's own drawn place (its
  // ballistics already) till it catches it and hands back, so nothing jumps. A meter that jumps, as
  // every meter did before phase 2, draws the effect as it says.
  let effectBallistics = $derived(METER_DEVICE_TYPES.has(String(core?.controlType ?? '')) ? meterBallistics(renderControl?._children?.Meter ?? {}) : null);
  let effectNeedle = $state(null);
  let needleFrame = 0;
  $effect(() => {
    const ballistics = effectBallistics;
    const going = Number.isFinite(effectValue);
    const needle = effectNeedle;
    if (!ballistics) { if (needle) effectNeedle = null; return; }
    if (!going && !needle) return;
    if (needleFrame || typeof requestAnimationFrame !== 'function') return;
    needleFrame = requestAnimationFrame(() => {
      needleFrame = 0;
      effectNeedle = effectNeedleStep(effectNeedle, { effect: effectValue, live: liveNormalized, now: nowMs(), ballistics: effectBallistics });
    });
  });
  onDestroy(() => { if (needleFrame && typeof cancelAnimationFrame === 'function') cancelAnimationFrame(needleFrame); needleFrame = 0; });
  // Till the spring's first step, the needle is where it was drawn.
  let drawnValue = $derived(effectNeedle ? effectNeedle.pos : effectBallistics && Number.isFinite(effectValue) ? liveNormalized : effectValue);
  $effect.pre(() => {
    const plays = valuePlays;
    untrack(() => {
      const seen = new Set();
      const now = nowMs();
      let fresh = false;
      for (const play of plays) {
        if (Number.isFinite(play.at)) continue;
        if (Number.isFinite(play.startedAt)) { fresh = true; continue; }
        const key = valuePlayKey(play);
        seen.add(key);
        if (!valueStarts.has(key)) valueStarts.set(key, now);
      }
      for (const key of [...valueStarts.keys()]) if (!seen.has(key)) valueStarts.delete(key);
      if (seen.size || fresh) valueNow = now;
    });
  });
  // A frame at a time while an effect runs: each step moves the clock on, and the clock moving is
  // what asks for the next. So it must always move. It reads performance.now(), the clock the runs'
  // starts are on, not the frame's timestamp, which can be behind a start set this frame; and
  // Chromium has been seen to hand two callbacks the same frame time, which left the clock where it
  // was, asked for nothing more, and held a knob on the first frame of its effect (2026-11-26: Ring
  // sweep drawn at 0 instead of its value, one panel open in three).
  $effect(() => {
    if (!drawnValueState.running || valueFrame || typeof requestAnimationFrame !== 'function') return;
    const step = () => { valueFrame = 0; valueNow = Math.max(nowMs(), valueNow + 0.001); };
    valueFrame = requestAnimationFrame(step);
  });
  onDestroy(() => { if (valueFrame && typeof cancelAnimationFrame === 'function') cancelAnimationFrame(valueFrame); valueFrame = 0; });
  // A control some scene waits on tells the runtime which states it enters (sceneRuntime.js): each
  // state that starts to hold, and `default` when the last one stops. Not on the first look, as the
  // keyframe player does not: a toggle that opens switched on does not set off its scene.
  let statesBefore = null;
  let reportsStates = $derived(!!(sceneStage?.fire && core?.id && stageFrame?.listeners?.state?.has?.(core.id)));
  $effect(() => {
    if (!reportsStates) { statesBefore = null; return; }
    const now = new Set((interactionRuntime?.activeStates ?? []).map((state) => String(state).trim().toLowerCase()).filter(Boolean));
    const before = statesBefore;
    statesBefore = now;
    if (!before) return;
    const id = core.id;
    untrack(() => {
      for (const state of now) if (!before.has(state)) sceneStage.fire({ type: 'state', controlId: id, to: state });
      if (now.size === 0 && before.size > 0) sceneStage.fire({ type: 'state', controlId: id, to: 'default' });
    });
  });
  // A control whose value drives a scene (a value clock, utils/sceneClock.js) reports its value as
  // it changes, the first look included: that is where the scene starts.
  let reportsValue = $derived(!!(sceneStage?.input && core?.id && stageFrame?.listeners?.value?.has?.(core.id)));
  $effect(() => {
    if (!reportsValue || keyframeValueKey == null) return;
    const normalized = Number(keyframeValueKey);
    if (!Number.isFinite(normalized)) return;
    const id = core.id;
    untrack(() => sceneStage.input(id, 'value', { normalized }));
  });
  let activeKeyframes = $derived(mergeKeyframeOutputs(playerKeyframes, sceneKeyframes));
  $effect(() => {
    const fired = activeKeyframes?.fired;
    if (fired?.length) noteAnimationsFired(core?.id, fired);
  });
  // What the control's animations turn and scale it about, when one says (keyframeAnimation.js
  // readOrigin); the middle otherwise.
  let rootOrigin = $derived(activeKeyframes?.parts?.get('')?.length ? activeKeyframes?.origins?.get('') ?? null : null);
  let rootKeyframeCSS = $derived(animationDeclaration(activeKeyframes?.parts?.get('') ?? null, { origin: rootOrigin }));

  // --- Text effects (utils/textEffects.js) -------------------------------------------------------
  // While a text effect plays on the control's own text, the text is drawn as pieces (letters,
  // words, lines or the whole), each with its own animation, a stagger after the last. A text SWAP
  // (trigger `textChange`) plays when the words change — a Label that shows a knob's name and, while
  // it is touched, its value: the words that left play their "out" effect on a ghost of the old text
  // while the new words play "in". Text drawn as SVG (an outline, a glow, a gradient fill) has no
  // pieces to cut; it plays the effect whole.
  const isSwapOut = (item) => item?.trigger?.type === 'textChange' && item.effect?.way === 'out';
  let ownTextEffects = $derived(activeKeyframes?.texts?.get('') ?? []);
  let liveTextEffect = $derived(ownTextEffects.filter((item) => !isSwapOut(item)).at(-1) ?? null);
  let ghostTextEffect = $derived(ownTextEffects.filter(isSwapOut).at(-1) ?? null);

  // What the words said before they last changed, line by line, for an odometer: only the letters
  // that differ roll (textEffects.js odometerChanged, wordsHistory).
  const linesBefore = wordsHistory((lines) => lines.join('\n'));

  /** Lines of text cut into pieces for one effect, each piece with its inline style; per line. */
  function textPiecesFor(lines, item) {
    const all = [];
    const odometer = item.effect.effect === 'odometer' && item.effect.split === 'letter';
    const before = odometer ? linesBefore(lines) : null;
    lines.forEach((line, index) => {
      const changed = odometer ? odometerChanged(line, before?.[index] ?? null) : null;
      splitText(line === '' ? '\u200B' : line, item.effect.split).forEach((piece, k) => {
        all.push({ ...piece, animated: piece.animated && changed?.[k] !== false, line: index });
      });
    });
    const seedText = `${core?.id ?? ''}:${item.name}`;
    // A reel's letters are windows on their columns (textEffects.js reelColumns).
    const styles = textPieceStyles(item.effect, all, { phase: item.phase, seedText, at: item.at ?? null, columns: true });
    const columns = reelColumns(item.effect, all, { seedText });
    const pieces = all.map((piece, index) => ({ ...piece, style: styles[index], column: columns[index] }));
    return lines.map((_, index) => pieces.filter((piece) => piece.line === index));
  }

  /**
   * Which text a swap waits for: `to` names 'value', 'name', or any change ('*' or none). Waiting for
   * the value means the words BECOMING the value: on a Label that swaps the two, a turn that changes
   * the value it already shows is the value following the knob, not a swap, and pushing every new
   * number in over the last drew two at once. A Label that shows only the value plays on each.
   */
  function swapMatches(trigger, shownAs, wasShownAs) {
    const to = trigger?.to ?? [];
    if (!to.length || to.includes('*')) return true;
    const now = String(shownAs ?? '').toLowerCase();
    if (!to.includes(now)) return false;
    return !(wasShownAs && String(wasShownAs).toLowerCase() === now && text?.shows === 'nameValue');
  }

  // The words as they were last drawn, so a change can leave a ghost of them; and the ghost.
  let shownTextFrame = { text: null, shownAs: '', lines: [], lineStyles: [], anchor: '', span: '', glyph: '' };
  let ghostText = $state(null);
  let ghostTimer = null;
  onDestroy(() => clearTimeout(ghostTimer));
  $effect(() => {
    const frame = {
      text: renderedTextContent,
      shownAs: String(text?.shownAs ?? ''),
      lines: svgTextLines,
      // Each line's alignment and spacing, as the live words carry it: a centred caption's ghost is
      // centred too, where its words were, not set flush left beside the new ones.
      lineStyles: textSet.usesCustomFlow ? [] : svgTextLines.map((_, index) => blockLinePaintStyles(index).join('; ')),
      anchor: textAnchorStyle,
      span: textSpanStyle,
      glyph: textGlyphStyle,
    };
    const live = previewSessionOverride != null;
    untrack(() => {
      const before = shownTextFrame;
      shownTextFrame = frame;
      if (!live || before.text === null || before.text === frame.text || !core?.id) return;
      const swaps = keyframeEntries.filter((entry) => entry.text && entry.trigger?.type === 'textChange'
        && swapMatches(entry.trigger, frame.shownAs, before.shownAs));
      if (!swaps.length) return;
      const out = swaps.find((entry) => entry.text.way === 'out');
      if (out && before.text) {
        clearTimeout(ghostTimer);
        ghostText = { ...before, seq: (ghostText?.seq ?? 0) + 1 };
        const count = splitText(before.text, out.text.split).filter((piece) => piece.animated).length;
        ghostTimer = setTimeout(() => { ghostText = null; }, textEffectSpan(out.text, count) + 80);
      }
      for (const entry of swaps) requestAnimationPlay(core.id, entry.name);
    });
  });
  // Colour frames reach the layers that paint as inherited custom properties. Only a control that
  // has any sets them; then it and every part set all four, so a pulse stays where it was put.
  let keyframeColours = $derived(activeKeyframes?.colours?.size ? activeKeyframes.colours : null);
  let rootColourCSS = $derived(keyframeColours ? colourVariables(keyframeColours.get('') ?? null) : '');
  // A meter or button drawn with its parts has no face of its own: the control's fill frames paint the
  // part that stands for it, its case or its key (utils/partsBody.js).
  // The control's own fill frames on the part that stands for it, where it has no face of its own:
  // a meter or button drawn with its parts, a knob's cap, a slider's track (utils/partsBody.js). A
  // knob or slider draws its parts in SliderFamilyRenderer, or in InteractivePartRenderer, as an SVG
  // shape, an HTML box or a line, so it takes whichever channel a frame aimed at the part would.
  let bodyPart = $derived(keyframeColours ? bodyPartOf(renderControl) : '');
  let anatomyColours = $derived(keyframeColours && hasAnatomy ? controlColoursOnBody(keyframeColours, bodyPart) : keyframeColours);
  let bodyColours = $derived(keyframeColours && !hasAnatomy ? controlColoursOnBody(keyframeColours, bodyPart, ['paint', 'shape', 'stroke']) : keyframeColours);
  let canvasTransformCSS = $derived.by(() => {
    const transforms = [];
    if (Math.abs(displayRotation) > 0.001) transforms.push(`rotate(${displayRotation}deg)`);
    if (Math.abs(renderScale - 1) > 0.001) transforms.push(`scale(${renderScale})`);
    if (!transforms.length) return '';
    // An animation turning the control about a point of its own (rootOrigin) sets the element's
    // transform-origin there, which the control's own rotation and scale share. Written about the
    // middle explicitly, they stay where they were: translate to the middle, turn, translate back.
    if (rootOrigin) {
      const dx = +((0.5 - rootOrigin.x) * 100).toFixed(3);
      const dy = +((0.5 - rootOrigin.y) * 100).toFixed(3);
      return `transform:translate(${dx}%, ${dy}%) ${transforms.join(' ')} translate(${-dx}%, ${-dy}%);`;
    }
    return `transform:${transforms.join(' ')}; transform-origin:center center;`;
  });

  // Resize handle definitions: [id, cursor, css-position]
  const ALL_HANDLES = [
    { id: 'tl', cursor: 'nwse-resize' },
    { id: 't',  cursor: 'ns-resize' },
    { id: 'tr', cursor: 'nesw-resize' },
    { id: 'l',  cursor: 'ew-resize' },
    { id: 'r',  cursor: 'ew-resize' },
    { id: 'bl', cursor: 'nesw-resize' },
    { id: 'b',  cursor: 'ns-resize' },
    { id: 'br', cursor: 'nwse-resize' },
  ];

  // A derived axis has no handle. Offering one that snaps back the instant you let go is worse
  // than offering none — the control looks broken rather than deliberate. Corners disappear when
  // EITHER of their axes is derived, since a corner drags both.
  let handles = $derived.by(() => {
    if (!fittedSelf) return ALL_HANDLES;
    const w = axisIsDerived(control, 'width');
    const h = axisIsDerived(control, 'height');
    return ALL_HANDLES.filter(({ id }) => {
      const dragsWidth = id.includes('l') || id.includes('r');
      const dragsHeight = id.includes('t') || id.includes('b');
      return !((dragsWidth && w) || (dragsHeight && h));
    });
  });

  // Screen-constant handles: the overlay lives inside the scaled surface, so
  // sizes are pre-divided by the zoom scale (see resizeHandleStyle).
  let handleStyle = $derived((id) => resizeHandleStyle(id, 1 / (scale || 1)));

  // --- Effects CSS (applied to .canvas-control and .control-content) ---
  let separateBackground = $derived(hasBackgroundEffects(background));
  // A knob's readout at its pointer's tip stands 22 px past the dial, and a knob drawn in a tight fit
  // fills its box: on a 100 px knob it stood up to 28 px past the box in every built-in set, and the
  // box cut it off. It is meant to hang outside (sliderGeometry.resolveCircularTrackMetrics), so a
  // knob's or slider's box lets its readout and thrown words hang, and the renderer cuts its drawing
  // to the box as the box did. Not where the control paints a fill of its own here, whose rounded
  // corners the box's clip cuts the drawing to.
  let labelsHang = $derived(isSliderControl && !hasAnatomy && !absorbedFillCSS);
  // Patterns (utils/patternLayers.js): the ones behind are drawn by BackgroundRenderer, the ones in
  // front here, after the text. They move in Preview, the player and the Animation tab's stage, and
  // are drawn still on the design canvas, which never moves on its own (the owner's decision,
  // docs/design/animation-designer.md) — and still under the Preview's Reduced motion switch as
  // under the OS one.
  let frontPatterns = $derived(!hasAnatomy && hasPatterns(background));
  // A fill absorbed onto .control-content is a colour or a gradient, and plays that channel's frames.
  let absorbedGradient = $derived(/gradient\(/.test(absorbedFillCSS ?? ''));
  let frontPatternClip = $derived(frontPatterns ? fillShapeCSS(background?._children?.Corners, displayW, displayH) : '');
  let patternsStill = $derived(editorInteractionEnabled !== false || interactionRuntime?.keyframes?.reducedMotion === true);
  let blendCSS  = $derived(buildBlendCSS(effects));
  // A stacking context of its own, unless a layer inside blends with what is behind (effectsCSS.js).
  let stacksAlone = $derived(!blendsThroughControl(control));
  let filterCSS = $derived(buildFilterCSS(effects));

  // A flat colour or a single gradient paints on `.control-content` itself instead of on a child
  // div. That element is `inset: 0` — the control's whole box — and an element's background paints
  // below every one of its children, which is exactly where the fill layer sat as the first of
  // them. See utils/plainFillCSS.js for what is refused and why.
  //
  // The one thing this does move: `.control-content` carries `overflow: hidden`, so a rounded fill
  // now rounds the clip as well as the paint. Content in the corner of a rounded control used to
  // be drawn outside its own visible shape; it is cut to it instead.
  // A fill whose image a keyframe animation moves (keyframeAnimation.js, AND AN IMAGE) is drawn as
  // a layer: absorbed onto .control-content, moving the picture would move the content with it.
  let imageMoves = $derived(!!keyframeColours?.get?.('')?.image?.length);
  let absorbedFillCSS = $derived(background && !imageMoves ? plainFillCSS(background, displayW, displayH) : null);

  function textShapeMaskId(kind = 'block') {
    return `text-shape-mask-${svgIdSeed}-${kind}`;
  }

  function textOutlineMaskId(kind = 'block') {
    return `text-outline-mask-${svgIdSeed}-${kind}`;
  }

  function textReflectionFadeGradientId(kind = 'block') {
    return `text-reflection-fade-gradient-${svgIdSeed}-${kind}`;
  }

  function textReflectionFadeMaskId(kind = 'block') {
    return `text-reflection-fade-mask-${svgIdSeed}-${kind}`;
  }

  function lineGeometryFor(kind, fontSection, fillSection) {
    return lineGeometry(kind, fontSection, fillSection, {
      inlineExtent: textBlockInlineExtent,
      centerX: textAxisCenter.x,
      centerY: textAxisCenter.y,
    });
  }

  function lineMaskId(kind, layer) {
    return `text-line-mask-${svgIdSeed}-${kind}-${layer}`;
  }

  function customFlowMaskId(kind, layer) {
    return `text-flow-mask-${svgIdSeed}-${kind}-${layer}`;
  }

  function drawTextMask(ctx, geometry, fontSection) {
    if (!hasText || !textPlacement) return;

    ctx.save();
    ctx.font = lineCanvasFont(fontSection, resolvedFontFamily);
    ctx.textBaseline = 'alphabetic';
    ctx.textAlign = 'left';
    ctx.fillStyle = '#FFF';

    if (textSet.isMirrored) {
      ctx.translate(textAxisCenter.x * 2, 0);
      ctx.scale(-1, 1);
    }

    if (glyphCharacterRects.length > 0) {
      const sortedRects = [...glyphCharacterRects].sort((a, b) => {
        const topDelta = a.top - b.top;
        if (Math.abs(topDelta) > 0.5) return topDelta;
        return a.left - b.left;
      });
      const lineGroups = [];

      for (const rect of sortedRects) {
        const currentGroup = lineGroups[lineGroups.length - 1];
        if (!currentGroup || Math.abs(rect.top - currentGroup.referenceTop) > 0.75) {
          lineGroups.push({
            referenceTop: rect.top,
            top: rect.top,
            chars: [rect],
          });
        } else {
          currentGroup.top = Math.min(currentGroup.top, rect.top);
          currentGroup.chars.push(rect);
        }
      }

      for (const group of lineGroups) {
        const baselineCandidates = group.chars
          .map((rect) => {
            if (!rect.char) return null;
            const metrics = ctx.measureText(rect.char);
            return rect.top + numberOr(metrics.actualBoundingBoxAscent, numberOr(fontSection?.size, 12) * 0.8);
          })
          .filter((value) => Number.isFinite(value))
          .sort((a, b) => a - b);
        const baselineY = baselineCandidates.length > 0
          ? baselineCandidates[Math.floor(baselineCandidates.length / 2)]
          : group.top + (numberOr(fontSection?.size, 12) * 0.8);

        for (const rect of group.chars) {
          if (!rect.char) continue;
          if (geometry.bottom <= rect.top || geometry.top >= rect.bottom) continue;

          const metrics = ctx.measureText(rect.char);
          const drawX = rect.left - numberOr(metrics.actualBoundingBoxLeft, 0);

          ctx.fillText(rect.char, drawX, baselineY);
        }
      }

      ctx.restore();
      return;
    }

    const fontSize = Math.max(1, numberOr(fontSection?.size, 12));
    const letterSpacing = numberOr(fontSection?.letterSpacing, 0);
    const wordSpacing = numberOr(fontSection?.wordSpacing, 0);
    const probe = ctx.measureText('Mg');
    const ascent = numberOr(probe.actualBoundingBoxAscent, fontSize * 0.8);
    const lineHeight = blockTextLayout.lineHeight;
    const baseLeft = textUnrotatedOrigin.left;
    const baseTop = textUnrotatedOrigin.top;
    const justification = textPosition?.justification ?? 'centred';
    const lineBoxWidth = blockTextLayout.lineBoxWidth > 0 ? blockTextLayout.lineBoxWidth : Math.max(0, textGlyphSize.width);

    for (let lineIndex = 0; lineIndex < blockTextLayout.lineEntries.length; lineIndex += 1) {
      const lineEntry = blockTextLayout.lineEntries[lineIndex] ?? null;
      const line = lineEntry?.text ?? '';
      const baselineY = baseTop + (lineIndex * lineHeight) + ascent;
      const lineWidth = numberOr(lineEntry?.visualWidth, measureCanvasLineWidth(ctx, line, letterSpacing, wordSpacing, fontSize));
      const resolvedWordSpacing = wordSpacing + numberOr(lineEntry?.extraWordSpacing, 0);
      const resolvedLetterSpacing = letterSpacing + numberOr(lineEntry?.extraLetterSpacing, 0);
      let cursorX = baseLeft;

      if (lineEntry?.fillWidthApplied === true) {
        cursorX = baseLeft;
      } else if (justification === 'top' || justification === 'centred' || justification === 'bottom') {
        cursorX += (lineBoxWidth - lineWidth) / 2;
      } else if (justification === 'right' || justification === 'topRight' || justification === 'bottomRight') {
        cursorX += lineBoxWidth - lineWidth;
      }

      const chars = Array.from(line);
      for (let charIndex = 0; charIndex < chars.length; charIndex += 1) {
        const char = chars[charIndex];
        const advance = measureGlyphAdvance(ctx, char, fontSize, resolvedWordSpacing);
        if (char.trim().length > 0) {
          ctx.fillText(char, cursorX, baselineY);
        }
        cursorX += advance;
        if (charIndex < chars.length - 1) {
          cursorX += resolvedLetterSpacing;
        }
      }
    }

    ctx.restore();
  }

  function buildLineSegmentsFromMask(geometry, fontSection, pixelWidth, pixelHeight, dpr) {
    const width = Math.max(0, geometry.right - geometry.left);
    if (width <= 0) return [];
    if (geometry.gap <= 0 || !hasText || !textPlacement || typeof document === 'undefined') {
      return [{ left: geometry.left, width }];
    }

    const maskCanvas = document.createElement('canvas');
    maskCanvas.width = pixelWidth;
    maskCanvas.height = pixelHeight;
    const maskCtx = maskCanvas.getContext('2d', { willReadFrequently: true });
    if (!maskCtx) {
      return [{ left: geometry.left, width }];
    }

    maskCtx.setTransform(dpr, 0, 0, dpr, 0, 0);
    maskCtx.clearRect(0, 0, displayW, displayH);
    drawTextMask(maskCtx, geometry, fontSection);

    const scanLeft = Math.max(0, Math.floor(geometry.left * dpr));
    const scanRight = Math.min(pixelWidth, Math.ceil(geometry.right * dpr));
    const scanTop = Math.max(0, Math.floor(geometry.top * dpr));
    const scanBottom = Math.min(pixelHeight, Math.ceil(geometry.bottom * dpr));
    const scanWidth = Math.max(0, scanRight - scanLeft);
    const scanHeight = Math.max(1, scanBottom - scanTop);

    if (scanWidth <= 0) return [];

    const alphaData = maskCtx.getImageData(scanLeft, scanTop, scanWidth, scanHeight).data;
    const occupiedColumns = new Array(scanWidth).fill(false);

    for (let x = 0; x < scanWidth; x += 1) {
      for (let y = 0; y < scanHeight; y += 1) {
        const alpha = alphaData[((y * scanWidth) + x) * 4 + 3];
        if (alpha > 64) {
          occupiedColumns[x] = true;
          break;
        }
      }
    }

    const gapColumns = Math.max(0, Math.round(geometry.gap * dpr));
    if (gapColumns > 0) {
      const expandedColumns = [...occupiedColumns];
      for (let x = 0; x < scanWidth; x += 1) {
        if (!occupiedColumns[x]) continue;
        const left = Math.max(0, x - gapColumns);
        const right = Math.min(scanWidth - 1, x + gapColumns);
        for (let i = left; i <= right; i += 1) {
          expandedColumns[i] = true;
        }
      }
      occupiedColumns.splice(0, occupiedColumns.length, ...expandedColumns);
    }

    const includedColumns = occupiedColumns.map((occupied) => !occupied);
    const minimumVisibleRun = Math.max(1, Math.round(Math.max(geometry.gap, geometry.thickness) * dpr));
    if (minimumVisibleRun > 1) {
      let runStart = -1;
      for (let x = 0; x <= scanWidth; x += 1) {
        const isVisible = x < scanWidth ? includedColumns[x] : false;
        if (isVisible) {
          if (runStart < 0) runStart = x;
          continue;
        }

        if (runStart >= 0) {
          const runLength = x - runStart;
          if (runLength < minimumVisibleRun) {
            for (let i = runStart; i < x; i += 1) {
              includedColumns[i] = false;
            }
          }
          runStart = -1;
        }
      }
    }

    const segments = [];
    let start = -1;
    for (let x = 0; x < scanWidth; x += 1) {
      if (includedColumns[x]) {
        if (start < 0) start = x;
        continue;
      }

      if (start >= 0) {
        segments.push({
          left: (scanLeft + start) / dpr,
          width: (x - start) / dpr,
        });
        start = -1;
      }
    }

    if (start >= 0) {
      segments.push({
        left: (scanLeft + start) / dpr,
        width: (scanWidth - start) / dpr,
      });
    }

    return segments.filter((segment) => segment.width > 0);
  }

  function renderLineLayerCanvas(canvasElement, targetLayer) {
    if (!canvasElement) return;

    const dpr = typeof window !== 'undefined' ? (window.devicePixelRatio ?? 1) : 1;
    const pixelWidth = Math.max(1, Math.round(displayW * dpr));
    const pixelHeight = Math.max(1, Math.round(displayH * dpr));

    if (canvasElement.width !== pixelWidth) canvasElement.width = pixelWidth;
    if (canvasElement.height !== pixelHeight) canvasElement.height = pixelHeight;

    const ctx = canvasElement.getContext('2d');
    if (!ctx) return;

    ctx.setTransform(dpr, 0, 0, dpr, 0, 0);
    ctx.clearRect(0, 0, displayW, displayH);

    for (const kind of ['underline', 'strikethrough', 'overline']) {
      if (textFont?.[kind] !== true) continue;
      if (lineLayerFor(kind, textFont) !== targetLayer) continue;

      const geometry = lineGeometryFor(kind, textFont, textFill);
      const width = Math.max(0, geometry.right - geometry.left);
      if (width <= 0 || geometry.thickness <= 0) continue;

      ctx.fillStyle = geometry.colour;
      const segments = measurePerfDebug(
        `text line mask ${core?.id ?? 'control'}`,
        () => buildLineSegmentsFromMask(geometry, textFont, pixelWidth, pixelHeight, dpr),
        {
          minDurationMs: 3,
          detail: `kind=${kind} width=${Math.round(width)} gap=${numberOr(geometry.gap, 0)}`,
        }
      );
      for (const segment of segments) {
        ctx.fillRect(segment.left, geometry.top, segment.width, geometry.thickness);
      }
    }
  }

  let textFill = $derived(text?._children?.Fill ?? null);
  let textFont = $derived(text?._children?.Font ?? null);
  // Words a button or a meter throws (utils/keyframeAnimation.js EMIT): words of its own or a count,
  // rising from the key or the meter (`centre`) or its top edge (`tip`), in its caption's colour and
  // face. Drawn here, beside the control's content and not in it, so the box does not cut them off as
  // they rise; each fades as it goes, and the player forgets it once it has flown. A knob's and a
  // slider's are the slider renderer's. The Components showcase's Button, and the Meter's "OVER".
  // A keyboard throws a note's name from the top of its key ("C4"), and a chord's from the middle of
  // its top edge ("Am7"), each in its own words.
  let keyWords = $derived.by(() => {
    const type = String(core?.controlType ?? '');
    const keyboard = type === 'Keyboard';
    if (!(BUTTON_DEVICE_TYPES.has(type) || METER_DEVICE_TYPES.has(type) || keyboard) || !activeKeyframes?.emits?.length) return [];
    const keyRects = keyboard ? new Map(keyboardKeys(renderControl, displayW, displayH).map((key) => [key.note, key.rect])) : null;
    return activeKeyframes.emits.map((word) => {
      const emit = word.emit;
      const said = emit.shows === 'count' ? String(word.count ?? 1)
        : emit.shows === 'note' ? noteLabel(Number(word.value))
          : emit.shows === 'chord' ? chordName(word.value)
            : (emit.words || '+1');
      const rect = emit.shows === 'note' ? keyRects?.get(Number(word.value)) : null;
      const left = rect ? rect.x + rect.w / 2 : displayW / 2;
      const top = rect ? rect.y : emit.from === 'tip' ? 0 : displayH / 2;
      const colour = emit.colour ? cssColor(emit.colour) : cssColor(textFill?.colour ?? 'FFFFFFFF');
      const family = textFont?.family ? `font-family:'${String(textFont.family).replace(/'/g, '')}', sans-serif` : '';
      return {
        id: word.id,
        text: said,
        style: [
          `left:${left.toFixed(1)}px`, `top:${top.toFixed(1)}px`, `color:${colour}`, `font-size:${emit.size}px`, family,
          `--ce-emit-y:${(-emit.travel).toFixed(1)}px`,
          `animation-duration:${Math.round(emit.duration)}ms`, `animation-delay:${Math.round(emit.delay)}ms`,
          `animation-timing-function:${emit.easing}, cubic-bezier(0.7, 0, 0.9, 0.45)`,
        ].filter(Boolean).join(';'),
      };
    });
  });
  let textMultiline = $derived(text?._children?.Multiline ?? null);
  let textEffects = $derived(text?._children?.Effects ?? null);
  let textPosition = $derived(text?._children?.Position ?? null);
  let contentLayoutMode = $derived(String(contentLayout?.mode ?? 'text_only'));
  // The lamp beside the legend (sectionDefaults ContentLayout `lamp`): an LED, a jewel or a lit
  // window, lit while the runtime says the control is checked, or a bat switch — a lever in a
  // round bezel, thrown up when checked and down when not, the amp and tape-deck toggle. It
  // takes its room from the padding on its side, so the text and icon move over rather than
  // sit on it.
  let lampKind = $derived(String(contentLayout?.lamp ?? 'none').toLowerCase());
  let hasLamp = $derived(['led', 'jewel', 'window', 'bat'].includes(lampKind) && !isRadioGroupControl);
  let lampSize = $derived(Math.max(3, numberOr(contentLayout?.lampSize, 9)));
  let lampGap = $derived(Math.max(0, numberOr(contentLayout?.lampGap, 8)));
  let lampOnRight = $derived(String(contentLayout?.lampSide ?? 'left') === 'right');
  let lampWidth = $derived(lampKind === 'window' ? lampSize * 2 : lampSize);
  // The lever's throw: the bezel is `lampSize` across and the lever reaches a bezel above or
  // below it, so a bat is as tall as three bezels.
  let lampHeight = $derived(lampKind === 'bat' ? lampSize * 3 : lampSize);
  let lampLit = $derived(interactionRuntime?.signals?.checked === true || interactionRuntime?.signals?.selectionActive === true);
  let lampStyle = $derived.by(() => {
    if (!hasLamp) return '';
    const inset = numberOr(contentLayout?.[lampOnRight ? 'paddingRight' : 'paddingLeft'], 8);
    const left = lampOnRight ? displayW - inset - lampWidth : inset;
    const top = (displayH - lampHeight) / 2;
    if (lampKind === 'bat') {
      // The lever is inline SVG (below); the box only places it.
      return [`left:${left}px`, `top:${top}px`, `width:${lampWidth}px`, `height:${lampHeight}px`].join('; ');
    }
    return [
      `left:${left}px`, `top:${top}px`, `width:${lampWidth}px`, `height:${lampSize}px`,
      lampFaceCss({ kind: lampKind, lit: lampLit, colour: contentLayout?.lampColour, offColour: contentLayout?.lampOffColour, bezelColour: contentLayout?.lampBezelColour, size: lampSize }),
    ].join('; ');
  });
  // The bat's inks: the bezel is the set's bezel colour, the lever the lamp colour when thrown up
  // and the off colour when down, and the ball on its end a lighter tone of the lever.
  let batInks = $derived.by(() => {
    if (lampKind !== 'bat') return null;
    const lever = lampCss(lampLit ? contentLayout?.lampColour : contentLayout?.lampOffColour, lampLit ? '#5B9BD5' : '#2C2C2C');
    const bezel = lampCss(contentLayout?.lampBezelColour, 'rgba(255,255,255,0.4)');
    return { lever, bezel };
  });
  // The layout paddings and gap and the text's own paddings and offset, in one object that stays
  // the same object while they are unchanged: see canvasControlContentBox.js. The lamp's size and
  // side are read only for a control that draws one.
  let lastContentBox = null;
  let contentBox = $derived(lastContentBox = resolveContentBox(contentLayout, textPosition, contentLayoutMode, icon,
    hasLamp ? { onRight: lampOnRight, width: lampWidth, gap: lampGap } : null, lastContentBox));
  // The case, script, wrap, fit, flow and orientation settings, resolved in one object that stays
  // the same object while they are unchanged: see canvasControlTextSettings.js.
  let lastTextSet = null;
  let textSet = $derived(lastTextSet = resolveTextSettings(textFont, textPosition, textMultiline, lastTextSet));
  let textFillMode = $derived(normalizeFillMode(textFill?.mode));
  // A Label of its own shows this control's text (a button's caption, utils/attachedLabels.js): the
  // control prints none, on its face or beside its key, so a set that draws it the other way never
  // doubles or loses it.
  let captionShownByLabel = $derived(String(core?.controlType ?? '') !== 'Label' && textShownOwners(panelControls).has(core?.id));
  // --- The Label's motion (utils/labelMotion.js; editor/LabelMotion.svelte) ------------------------------
  // In Preview and the plug-in only. Its Demo says words in place of the label's own (`labelDemoText`), so
  // the text engine's swaps play on each change; in Preview only (`__testSignals`), and never on a label
  // whose words are something it shows.
  let labelSection = $derived(String(core?.controlType ?? '') === 'Label' ? (renderControl?._children?.Label ?? null) : null);
  let { motion: labelMotion, live: labelLive } = $derived(motionDrawn('Label', labelSection, onPreviewSurface));
  let labelFx = $derived(labelLive && !$systemReducedMotion);
  let labelDemoAllowed = $derived(labelSection?.__testSignals !== false && !text?.shows);
  let labelDemoText = $state(null);

  // --- The Combobox's motion (utils/comboboxMotion.js; editor/ComboboxMotion.svelte) ----------------------
  // In Preview and the plug-in only. Its Demo shows an option in place of the chosen one (drawn, never
  // sent), so the text engine's swaps play; in Preview only (`__testSignals`). The arrow turns over while
  // the list is open; the list itself is the Preview surface's.
  let comboboxSection = $derived(isComboboxControl ? (renderControl?._children?.Combobox ?? null) : null);
  let { motion: comboboxMotion, live: comboboxLive } = $derived(motionDrawn('Combobox', comboboxSection, onPreviewSurface));
  let comboboxDemoText = $state(null);

  let rawTextContent = $derived.by(() => {
    if (labelLive && labelDemoText != null) return labelDemoText;
    if (comboboxLive && comboboxDemoText != null) return comboboxDemoText;
    if (captionShownByLabel) return '';
    const isSelectorFace = buttonType === 'cyclic' || buttonType === 'combobox';
    if (isSelectorFace && interactionRuntime?.signals?.valueDisplay !== undefined) {
      return String(interactionRuntime.signals.valueDisplay ?? '');
    }

    // No runtime: the plain editor canvas. A selector still has to show the row it will open
    // on, or the canvas disagrees with preview about the same control -- "Option 1" against
    // "Clean" -- and the disagreement is invisible until you run it. Same resolution preview
    // uses, so the two cannot say different things.
    if (isSelectorFace) {
      return String(resolveInteractionContext(renderControl, appliedPreviewSession).valueDisplay ?? '');
    }

    // A Label that shows something of a control (utils/labelShows.js): on the editor's canvas its
    // words come from the control as it is authored; in Preview, the player and the plug-in the
    // surface has already written the live words into its text (applyLabelShowsSource).
    if (editorInteractionEnabled !== false && text?.shows) {
      const shown = authoredShownText(renderControl, panelControls);
      if (shown !== null) return shown;
    }

    return String(text?.content ?? '');
  });
  let casedTextContent = $derived.by(() => applyTextCaseMode(rawTextContent, textSet.caseMode));
  let renderedTextContent = $derived.by(() => applyTextReadingOrientation(casedTextContent, textSet.readingOrientation));
  // An image or texture fill's picture: a data or web URL as it is, a library file once it has loaded.
  function textFillSourceUrl(source) {
    if (!source) return '';
    if (source.startsWith('data:') || /^https?:/i.test(source)) return source;
    loadFile(source);
    return $fileCache[source] ?? '';
  }
  let textFillLayerStyle = $derived.by(() => buildTextFillLayerStyle(textFill,
    textFillSourceUrl(String(textFill?.imageSrc ?? '')), textFillSourceUrl(String(textFill?.textureSrc ?? ''))));
  let textContentWidth = $derived(Math.max(0, displayW - contentBox.textPaddingLeft - contentBox.textPaddingRight));
  let textContentHeight = $derived(Math.max(0, displayH - contentBox.textPaddingTop - contentBox.textPaddingBottom));
  let textMeasureMaxWidth = $derived.by(() => {
    if (textSet.usesCustomFlow) return textContentWidth;
    return isQuarterTurnAngle(textSet.rotationDegrees) ? textContentHeight : textContentWidth;
  });
  let hasText = $derived(!hasAnatomy && !isRadioGroupControl && !isListboxControl && !isTextInput && (!ownRenderer || ownRenderer === 'LcdDisplay') && !!text && renderedTextContent.length > 0 && contentLayoutMode !== 'icon_only');
  // Every value the text effect layers are drawn from, in one object: see canvasControlTextEffects.js
  // for why it is not sixty-eight deriveds.
  let textFx = $derived(resolveTextEffects(textEffects, textFill));
  let needsVisualTextFill = $derived(textFillMode !== 'solid');
  // Custom-flow text cannot use the masked foreignObject fill (WebView2 drops it), so a texture
  // fill is painted natively as an SVG pattern instead of being dropped.
  let textFillTextureUrl = $derived(textFillSourceUrl(String(textFill?.textureSrc ?? '')));
  let customTextureFill = $derived(textSet.usesCustomFlow && textFillMode === 'texture' && !!textFillTextureUrl);
  let customTextureSize = $derived(Math.max(8, 64 * Math.max(0.1, numberOr(textFill?.textureTileScale, 1))));
  let customTextureOpacity = $derived(Math.max(0, Math.min(1, numberOr(textFill?.textureOpacity, 100) / 100)));
  let resolvedStoredFont = $derived.by(() => {
    const requestedFamily = textFont?.family ?? '';
    if (!requestedFamily) return null;

    const byCssFamily = $storedFonts.find((font) => font.cssFamily === requestedFamily && font.enabled);
    if (byCssFamily) return byCssFamily;

    const matchingFamilyFonts = $storedFonts.filter((font) => font.family === requestedFamily && font.enabled);
    if (matchingFamilyFonts.length === 0) return null;

    const wantsItalic = textFont?.style === 'Italic';
    return matchingFamilyFonts.find((font) => (font.fontStyle === 'italic') === wantsItalic)
      ?? matchingFamilyFonts[0];
  });
  $effect(() => {
    if (!resolvedStoredFont) return;
    ensureStoredFontLoaded(resolvedStoredFont, { delayMs: 0 });
  });
  let resolvedFontFamily = $derived(resolvedStoredFont?.cssFamily ?? textFont?.family ?? 'Arial');
  let controlContentElement = $state(null);
  let textGlyphElement = $state(null);
  let domTextGlyphSize = $state({ width: 0, height: 0 });
  let domGlyphCharacterRects = $state.raw([]);
  let lineCanvasBackElement = $state(null);
  let lineCanvasFrontElement = $state(null);
  let sourceTextLines = $derived(renderedTextContent.split(/\r\n|\r|\n/));
  let blockTextLayoutState = $derived.by(() => {
    const runLayout = () => buildBlockTextLayoutState(renderedTextContent, {
      fontSection: textFont,
      family: resolvedFontFamily,
      maxWidth: textMeasureMaxWidth,
      maxHeight: textContentHeight,
      forceLineBoxWidth: textSet.forceLineBoxWidth,
      wrapMode: textSet.wrapMode,
      paragraphMode: textSet.paragraphMode,
      justifyLastLine: textSet.justifyLastLine,
      lastLineAlign: textSet.lastLineAlign,
      overflowMode: textSet.overflowMode,
      maxLines: textSet.maxLines,
      fitMode: textSet.fitMode,
      lineHeightMultiplier: textSet.lineHeightMultiplier,
    });

    if (!text || renderedTextContent.length === 0) {
      return runLayout();
    }

    return measurePerfDebug(
      `text block layout ${core?.id ?? 'control'}`,
      runLayout,
      {
        minDurationMs: 4,
        detail: `chars=${renderedTextContent.length} wrap=${textSet.wrapMode} fit=${textSet.fitMode}`,
      }
    );
  });
  let blockTextLayout = $derived(blockTextLayoutState.layout);
  let blockTextFitScale = $derived(textSet.usesCustomFlow ? 1 : blockTextLayoutState.fitScale);
  let displayedBlockTextContent = $derived(blockTextLayout.renderedContent);
  let blockTextLineEntries = $derived(textSet.usesCustomFlow ? [] : blockTextLayout.lineEntries);
  let textBlockInlineExtent = $derived.by(() => Math.max(0, blockTextLayout.lineBoxWidth || textMeasureMaxWidth));
  let svgTextLines = $derived(textSet.usesCustomFlow ? sourceTextLines : blockTextLayout.lines);
  let customTextLayout = $derived.by(() => {
    if (!textSet.usesCustomFlow) {
      return {
        glyphs: [],
        lineEntries: [],
        lineHeight: Math.max(1, numberOr(textFont?.size, 12)),
        bounds: {
          minX: 0,
          maxX: 0,
          minY: 0,
          maxY: 0,
          width: 0,
          height: 0,
          centerX: 0,
          centerY: 0,
        },
      };
    }

    const runLayout = () => buildCustomTextFlowLayout(sourceTextLines, {
      mode: textSet.flowMode,
      angle: textSet.flowAngle,
      stepX: numberOr(textPosition?.flowStepX, Math.max(6, numberOr(textFont?.size, 12) * 0.6)),
      stepY: numberOr(textPosition?.flowStepY, Math.max(6, numberOr(textFont?.size, 12) * 0.45)),
      radius: Math.max(1, numberOr(textPosition?.flowRadius, Math.max(18, numberOr(textFont?.size, 12) * 3))),
      sweep: numberOr(textPosition?.flowSweep, 180),
      wordSpacing: textSet.wordSpacing,
      distribution: String(textPosition?.flowDistribution ?? 'natural'),
      facing: String(textPosition?.flowFacing ?? 'path'),
      side: String(textPosition?.flowSide ?? 'center'),
      reverse: textPosition?.flowReverse === true,
      startOffset: numberOr(textPosition?.flowStartOffset, 0),
      fixedAdvance: numberOr(textPosition?.flowFixedAdvance, 0),
      amplitude: numberOr(textPosition?.flowAmplitude, 18),
      frequency: numberOr(textPosition?.flowFrequency, 1),
      turns: numberOr(textPosition?.flowTurns, 2),
      perimeterInset: numberOr(textPosition?.flowPerimeterInset, 0),
      stairUnit: String(textPosition?.flowStairUnit ?? 'character'),
      boxWidth: textContentWidth,
      boxHeight: textContentHeight,
      polylinePoints: textPosition?.flowPolylinePoints,
      freehandPoints: textPosition?.flowFreehandPoints,
      bezierPoints: {
        start: { x: textPosition?.flowPathStartX, y: textPosition?.flowPathStartY },
        c1: { x: textPosition?.flowPathC1X, y: textPosition?.flowPathC1Y },
        c2: { x: textPosition?.flowPathC2X, y: textPosition?.flowPathC2Y },
        end: { x: textPosition?.flowPathEndX, y: textPosition?.flowPathEndY },
      },
      lineHeight: Math.max(1, numberOr(textFont?.size, 12) * textSet.lineHeightMultiplier),
      fontSection: textFont,
      family: resolvedFontFamily,
    });

    if (!text || renderedTextContent.length === 0) {
      return runLayout();
    }

    return measurePerfDebug(
      `text custom flow ${core?.id ?? 'control'}`,
      runLayout,
      {
        minDurationMs: 4,
        detail: `mode=${textSet.flowMode} chars=${renderedTextContent.length}`,
      }
    );
  });
  let textGlyphSize = $derived.by(() => (
    textSet.usesCustomFlow
      ? {
        width: customTextLayout.bounds.width,
        height: customTextLayout.bounds.height,
      }
      : domTextGlyphSize
  ));
  let glyphCharacterRects = $derived.by(() => (textSet.usesCustomFlow ? [] : domGlyphCharacterRects));
  let nativePreviewKey = $derived.by(() => {
    if (!resolvedStoredFont?.id || !hasText || textSet.usesCustomFlow) return '';
    return [
      'canvas',
      resolvedStoredFont.id,
      displayedBlockTextContent,
      displayW,
      displayH,
      textFont?.size ?? 12,
      textFill?.colour ?? 'FFFFFFFF',
      textPosition?.justification ?? 'centred',
      contentBox.textPaddingLeft,
      contentBox.textPaddingRight,
      contentBox.textPaddingTop,
      contentBox.textPaddingBottom,
      textSet.readingOrientation,
      textSet.flowMode,
      textSet.flowAngle,
      textFont?.style ?? 'Normal',
      textFont?.wordSpacing ?? 0,
      textFont?.letterSpacing ?? 0,
      textSet.wrapMode,
      textSet.paragraphMode,
      textSet.overflowMode,
      textSet.maxLines,
      textSet.fitMode,
      textSet.lineHeightMultiplier,
      textEffects?.outlineEnabled === true,
      textEffects?.outlineThickness ?? textEffects?.outlineWidth ?? 1,
      textEffects?.outlineDistance ?? 0,
      textEffects?.outlineFill !== false,
      textEffects?.outlineColour ?? 'FF000000',
      textEffects?.outlineJoin ?? 'round',
      textEffects?.shadowEnabled === true,
      textEffects?.shadowOffsetX ?? 1,
      textEffects?.shadowOffsetY ?? 1,
      textEffects?.shadowBlur ?? 2,
      textEffects?.shadowColour ?? '80000000',
      textEffects?.glowEnabled === true,
      textEffects?.glowSize ?? 4,
      textEffects?.glowIntensity ?? 1,
      textEffects?.glowColour ?? '80FFFFFF',
      textEffects?.reflectionEnabled === true,
      textEffects?.reflectionAngle ?? 90,
      textEffects?.reflectionDistance ?? 8,
      textEffects?.reflectionIntensity ?? 0.45,
      textEffects?.reflectionBlur ?? 2,
      textEffects?.reflectionColour ?? 'FFFFFFFF',
    ].join(':');
  });
  let nativePreviewData = $derived(nativePreviewKey ? ($nativeFontPreviews[nativePreviewKey]?.data ?? '') : '');
  let shouldUseNativeTextPreview = $derived(false);

  $effect(() => {
    if (!shouldUseNativeTextPreview || !resolvedStoredFont?.localDataUrl || !hasText || !nativePreviewKey) return;

    requestNativeFontPreview(nativePreviewKey, {
      fontData: resolvedStoredFont.localDataUrl,
      familyName: resolvedStoredFont.family,
      styleName: resolvedStoredFont.styleName || (resolvedStoredFont.fontStyle === 'italic' ? 'Italic' : 'Regular'),
      text: displayedBlockTextContent,
      width: Math.max(1, Math.round(displayW)),
      height: Math.max(1, Math.round(displayH)),
      fontSize: Number(textFont?.size ?? 12),
      colour: String(textFill?.colour ?? 'FFFFFFFF'),
      justification: String(textPosition?.justification ?? 'centred'),
      paddingLeft: Number(contentBox.textPaddingLeft),
      paddingRight: Number(contentBox.textPaddingRight),
      paddingTop: Number(contentBox.textPaddingTop),
      paddingBottom: Number(contentBox.textPaddingBottom),
      italic: textFont?.style === 'Italic' || resolvedStoredFont.fontStyle === 'italic',
      underline: false,
      wordSpacing: Number(textFont?.wordSpacing ?? 0),
      letterSpacing: Number(textFont?.letterSpacing ?? 0),
      paragraphMode: textSet.paragraphMode,
    });
  });
  let textStyle = $derived.by(() => {
    if (!hasText) return '';
    return [
      `padding:${contentBox.textPaddingTop}px ${contentBox.textPaddingRight}px ${contentBox.textPaddingBottom}px ${contentBox.textPaddingLeft}px`,
      `z-index:${numberOr(contentLayout?.textZIndex, 2)}`,
    ].join('; ');
  });
  let textLayoutBounds = $derived.by(() => {
    if (textSet.usesCustomFlow) {
      return {
        width: customTextLayout.bounds.width,
        height: customTextLayout.bounds.height,
      };
    }
    // Use the same pre-measurement width as textUnrotatedOrigin. Otherwise a frozen
    // left/right-aligned label computes its centre from zero but subtracts half a full
    // line box below, clipping the first half of "Roland" and the TONE legends.
    const baseWidth = (Math.max(0, domTextGlyphSize.width) || Math.max(0, Math.round(blockTextLayout.lineBoxWidth || 0))) * blockTextFitScale;
    // Detached scenery has no DOM measurement. Match the explicit CSS line box
    // (including multiline and integer offsetHeight rounding), not just font size.
    const baseHeight = Math.max(0, domTextGlyphSize.height || Math.round(blockTextLayout.lineHeight * Math.max(1, blockTextLayout.lines.length))) * blockTextFitScale;
    return rotatedBoxSize(baseWidth, baseHeight, textSet.rotationDegrees);
  });
  let textPlacement = $derived.by(() => {
    if (!hasText) return null;

    const glyphWidth = textLayoutBounds.width;
    const glyphHeight = textLayoutBounds.height;
    const justification = textPosition?.justification ?? 'centred';

    let left = contentBox.textPaddingLeft;
    let top = contentBox.textPaddingTop;

    switch (justification) {
      case 'top':
      case 'centred':
      case 'bottom':
        left += (textContentWidth - glyphWidth) / 2;
        break;
      case 'right':
      case 'topRight':
      case 'bottomRight':
        left += textContentWidth - glyphWidth;
        break;
      default:
        break;
    }

    switch (justification) {
      case 'left':
      case 'centred':
      case 'right':
        top += (textContentHeight - glyphHeight) / 2;
        break;
      case 'bottom':
      case 'bottomLeft':
      case 'bottomRight':
        top += textContentHeight - glyphHeight;
        break;
      default:
        break;
    }

    return { left, top, width: glyphWidth, height: glyphHeight };
  });
  let textUnrotatedOrigin = $derived.by(() => {
    // The DOM measurement, but never zero. This origin subtracts half the block's width from the
    // centre, so a width of 0 puts the block's LEFT edge at the centre — and until the measuring
    // effect has committed (or wherever it never does), that is exactly what happened: every
    // centred label started at its box's midpoint and ran off the right edge, so "CATEGORY"
    // rendered as "CATEG" and "LEVEL" as "LEV", cut mid-glyph. The layout engine has already
    // measured the same lines itself — its lineBoxWidth is the width the span is styled to — so an
    // unanswered DOM measurement falls back to that instead of to nothing.
    const width = Math.max(0, domTextGlyphSize.width)
      || Math.max(0, Math.round(blockTextLayout.lineBoxWidth || 0))
      || Math.max(0, textLayoutBounds.width || 0);
    const height = Math.max(0, domTextGlyphSize.height || Math.round(blockTextLayout.lineHeight * Math.max(1, blockTextLayout.lines.length)));
    return {
      left: textAxisCenter.x - (width / 2),
      top: textAxisCenter.y - (height / 2),
      width,
      height,
    };
  });
  /**
   * Where the text block sits. Emitted onto `.text-span` alongside textSpanStyle.
   *
   * These were two elements: an absolutely positioned `.text-anchor` div wrapping a
   * `position:relative; display:inline-block` `.text-span`. That is one DOM node per text-bearing
   * control — 225 on the GAIA panel — and it also placed the text wrong. An inline-block sits on a
   * line box and is aligned by BASELINE, so when the span was shorter than the strut of the div
   * around it, it was pushed down inside its own anchor. Short single-line text rendered ~2px low;
   * text of two lines or more grew past the strut, dominated the line box, and came out right. That
   * is the "Top/Center/Bottom drifts and flips" this used to warn about: not the anchor arithmetic,
   * which was correct, but an inline-block quietly moving underneath it, by an amount that depended
   * on the font and the line-height.
   *
   * One absolutely positioned element has no line box to be aligned within, so it lands where it is
   * put. browser-checks/textPlacement.mjs measures all nine justifications across eleven variants
   * against the rule this code claims to implement — top edge at the top padding, centred in the
   * padded box, bottom edge at the bottom padding. The old structure fails twelve of those; this one
   * passes all of them.
   *
   * Underline/overline/strike still live in their own layers and must never be folded back into this
   * placement — they are decoration around the glyphs, and including them would put the block where
   * the decoration is rather than where the text is.
   */
  let textAnchorStyle = $derived.by(() => {
    if (!hasText || !textPlacement || textSet.usesCustomFlow) return '';
    const anchorMaxWidth = Math.max(0, Math.max(textMeasureMaxWidth, blockTextLayout.lineBoxWidth || 0));
    return [
      `left:${textUnrotatedOrigin.left}px`,
      `top:${textUnrotatedOrigin.top}px`,
      'width:max-content',
      `max-width:${anchorMaxWidth}px`,
    ].join('; ');
  });
  // Label->Text->Position stays locked to glyph bounds only.
  let textAxisCenter = $derived.by(() => {
    const baseLeft = textPlacement?.left ?? contentBox.textPaddingLeft;
    const baseTop = textPlacement?.top ?? contentBox.textPaddingTop;
    const glyphWidth = textPlacement?.width ?? textLayoutBounds.width;
    const glyphHeight = textPlacement?.height ?? textLayoutBounds.height;

    return {
      x: baseLeft + (glyphWidth / 2) + contentBox.textOffsetX,
      y: baseTop + (glyphHeight / 2) + contentBox.textOffsetY - textSet.scriptBaselineShift,
    };
  });
  let svgTextAnchor = $derived(svgTextAnchorFor(textPosition?.justification ?? 'centred'));
  let customTextOrigin = $derived.by(() => ({
    x: textAxisCenter.x - customTextLayout.bounds.centerX,
    y: textAxisCenter.y - customTextLayout.bounds.centerY,
  }));
  let customTextTranslateTransform = $derived.by(() => `translate(${customTextOrigin.x} ${customTextOrigin.y})`);
  // Block text's SVG transform: the fit scale about the text's centre, then its rotation.
  let textSvgBlockTransform = $derived.by(() => {
    if (textSet.usesCustomFlow) return null;
    const parts = [];
    if (!(Math.abs(blockTextFitScale - 1) < 0.001)) {
      parts.push(`translate(${textAxisCenter.x} ${textAxisCenter.y}) scale(${blockTextFitScale}) translate(${-textAxisCenter.x} ${-textAxisCenter.y})`);
    }
    if (textSet.rotationDegrees) parts.push(`rotate(${textSet.rotationDegrees} ${textAxisCenter.x} ${textAxisCenter.y})`);
    return parts.length > 0 ? parts.join(' ') : null;
  });
  let textSvgMirrorTransform = $derived.by(() =>
    textSet.isMirrored ? `translate(${textAxisCenter.x * 2} 0) scale(-1 1)` : null
  );
  // How far the text reaches along the reflection's axis, which the fade is measured against.
  function textReflectionSourceProjectionRange() {
    const corners = [];

    if (textSet.usesCustomFlow) {
      const minX = customTextOrigin.x + customTextLayout.bounds.minX;
      const maxX = customTextOrigin.x + customTextLayout.bounds.maxX;
      const minY = customTextOrigin.y + customTextLayout.bounds.minY;
      const maxY = customTextOrigin.y + customTextLayout.bounds.maxY;
      corners.push(
        { x: minX, y: minY },
        { x: maxX, y: minY },
        { x: maxX, y: maxY },
        { x: minX, y: maxY },
      );
    } else {
      const left = textUnrotatedOrigin.left;
      const right = textUnrotatedOrigin.left + textUnrotatedOrigin.width;
      const top = textUnrotatedOrigin.top;
      const bottom = textUnrotatedOrigin.top + textUnrotatedOrigin.height;
      corners.push(
        { x: left, y: top },
        { x: right, y: top },
        { x: right, y: bottom },
        { x: left, y: bottom },
      );
    }

    const transformedCorners = corners.map((corner) => {
      let point = corner;
      if (!textSet.usesCustomFlow && textSet.rotationDegrees) {
        point = rotatePointAround(point.x, point.y, textAxisCenter.x, textAxisCenter.y, textSet.rotationDegrees);
      }
      if (textSet.isMirrored) {
        point = mirrorPointHorizontally(point.x, point.y, textAxisCenter.x);
      }
      return point;
    });

    const projections = transformedCorners.map((point) =>
      projectPointOntoAxis(point.x, point.y, textAxisCenter.x, textAxisCenter.y, textFx.reflectionAngle)
    );
    return {
      min: Math.min(...projections, 0),
      max: Math.max(...projections, 0),
    };
  }
  let textReflectionFadeSpec = $derived.by(() => (
    textFx.reflectionEnabled
      ? buildReflectionFadeSpec(
        textAxisCenter.x,
        textAxisCenter.y,
        textFx.reflectionAngle,
        textFx.reflectionDistance,
        textEffects?.reflectionFadeMode,
        textEffects?.reflectionFadeAmount,
        textReflectionSourceProjectionRange()
      )
      : null
  ));
  let textReflectionFadeEnabled = $derived(textReflectionFadeSpec !== null);
  let svgTextLineHeight = $derived.by(() => {
    if (textSet.usesCustomFlow) return customTextLayout.lineHeight;
    return blockTextLayout.lineHeight;
  });
  let svgTextFontMetrics = $derived.by(() =>
    measureFontMetrics(
      textFont,
      resolvedFontFamily,
      svgTextLines.find((line) => /\S/.test(line)) ?? 'Hg'
    )
  );
  const svgBlockTextDominantBaseline = 'alphabetic';
  let svgTextBaseX = $derived.by(() => {
    const left = textUnrotatedOrigin.left;
    // The origin's width, which falls back to the layout's line box, not the raw DOM measurement.
    // Folded scenery is baked in a detached element (utils/sceneryMarkupCache.js), where nothing is
    // ever measured: with the raw width of 0 a centred line was anchored at the line box's LEFT
    // edge, so a label with a text shadow or glow (drawn here, as SVG) lost its left half —
    // "Cutoff" read "toff". The same trap textUnrotatedOrigin documents for the DOM text.
    const width = Math.max(0, textUnrotatedOrigin.width);

    if (svgTextAnchor === 'start') return left;
    if (svgTextAnchor === 'end') return left + width;
    return left + (width / 2);
  });
  // The first baseline: the ascent, below half the leading the line height adds to the ink.
  let svgTextBaseY = $derived.by(() => {
    const { ascent, descent } = svgTextFontMetrics;
    const extraLeading = Math.max(0, svgTextLineHeight - Math.max(1, ascent + descent));
    return textUnrotatedOrigin.top + ((extraLeading / 2) + ascent);
  });
  // The font of SVG-drawn text, block or custom flow alike (svgTextStyleFor adds a layer's blur).
  let svgTextMaskStyle = $derived.by(() => {
    const weightValue = textFont?.weightValue ?? (textFont?.weight === 'Bold' ? 700 : 400);
    const styles = [
      `font-family:'${resolvedFontFamily}'`,
      `font-size:${(textFont?.size ?? 12) * textSet.scriptScale}px`,
      `font-weight:${weightValue}`,
      `font-style:${textFont?.style === 'Italic' ? 'italic' : 'normal'}`,
      `letter-spacing:${textFont?.letterSpacing ?? 0}px`,
      `word-spacing:${textSet.wordSpacing}px`,
      `font-feature-settings:${textSet.fontFeatureSettings || 'normal'}`,
      `font-variation-settings:${textSet.fontVariationSettings || 'normal'}`,
      `font-variant-caps:${textSet.variantCaps}`,
      'white-space:pre',
    ];
    return styles.join('; ');
  });
  let customFlowDecorations = $derived.by(() => ({
    underline: buildCustomFlowDecorationFor('underline', customTextLayout, textFont, textFill),
    strikethrough: buildCustomFlowDecorationFor('strikethrough', customTextLayout, textFont, textFill),
    overline: buildCustomFlowDecorationFor('overline', customTextLayout, textFont, textFill),
  }));

  function blockTextLineEntryFor(index) {
    return blockTextLineEntries[index] ?? null;
  }

  function blockLineWordSpacingFor(index) {
    return textSet.wordSpacing + numberOr(blockTextLineEntryFor(index)?.extraWordSpacing, 0);
  }

  function blockLineLetterSpacingFor(index) {
    return numberOr(textFont?.letterSpacing, 0) + numberOr(blockTextLineEntryFor(index)?.extraLetterSpacing, 0);
  }

  function blockLineEffectiveAlign(index) {
    const override = String(blockTextLineEntryFor(index)?.align ?? 'inherit');
    if (override === 'left' || override === 'right' || override === 'centred') {
      return textAlignFor(override);
    }
    return textAlignFor(textPosition?.justification ?? 'centred');
  }

  function blockLineFillWidthApplied(index) {
    return blockTextLineEntryFor(index)?.fillWidthApplied === true;
  }

  /**
   * The declarations a line needs wherever it is drawn: how it sits in its box and how its glyphs
   * are spaced. Split out from the element's own `display` because a line folded into the span
   * must NOT bring that with it — the span is an inline-block, and blockifying it would change how
   * the line box around it is built for a saving of nothing.
   */
  function blockLinePaintStyles(index) {
    const styles = [
      'white-space:pre',
      `text-align:${blockLineFillWidthApplied(index) ? 'left' : blockLineEffectiveAlign(index)}`,
      `letter-spacing:${blockLineLetterSpacingFor(index)}px`,
      `word-spacing:${blockLineWordSpacingFor(index)}px`,
    ];
    if (blockTextLayout.lineBoxWidth > 0) styles.push(`width:${blockTextLayout.lineBoxWidth}px`);
    return styles;
  }

  function blockLineDomStyleFor(index) {
    if (textSet.usesCustomFlow) return '';
    return ['display:block', ...blockLinePaintStyles(index)].join('; ');
  }

  // A caption is usually one line, and one line needs no box of its own: alignment and spacing say
  // the same thing on the span that carries the face. Two or more do need their own, because each
  // can hold its own alignment and its own justification spacing.
  let foldsSoleLine = $derived(!textSet.usesCustomFlow && svgTextLines.length === 1);
  let soleLineStyle = $derived(foldsSoleLine ? blockLinePaintStyles(0).join('; ') : '');

  function blockLineDomText(line) {
    return line === '' ? '\u200B' : line;
  }

  function blockSvgLineXFor(index) {
    if (blockLineFillWidthApplied(index)) return textUnrotatedOrigin.left;
    const align = blockLineEffectiveAlign(index);
    if (align === 'left') return textUnrotatedOrigin.left;
    if (align === 'right') return textUnrotatedOrigin.left + Math.max(0, textUnrotatedOrigin.width);
    return svgTextBaseX;
  }

  function blockSvgLineAnchorFor(index) {
    if (blockLineFillWidthApplied(index)) return 'start';
    const align = blockLineEffectiveAlign(index);
    if (align === 'left') return 'start';
    if (align === 'right') return 'end';
    return 'middle';
  }

  function blockSvgLineStyleFor(index, baseStyle) {
    return [
      baseStyle,
      `letter-spacing:${blockLineLetterSpacingFor(index)}px`,
      `word-spacing:${blockLineWordSpacingFor(index)}px`,
    ].join('; ');
  }

  let textSpanStyle = $derived.by(() => {
    if (!hasText || textSet.usesCustomFlow) return '';
    const weightValue = textFont?.weightValue ?? (textFont?.weight === 'Bold' ? 700 : 400);
    const styles = [
      `font-family:'${resolvedFontFamily}'`,
      `font-size:${(textFont?.size ?? 12) * textSet.scriptScale}px`,
      `font-weight:${weightValue}`,
      `font-style:${textFont?.style === 'Italic' ? 'italic' : 'normal'}`,
      `line-height:${blockTextLayout.lineHeight}px`,
      'width:max-content',
      `color:${cssColor(textFill?.colour ?? 'FFFFFFFF')}`,
      `font-feature-settings:${textSet.fontFeatureSettings || 'normal'}`,
      `font-variation-settings:${textSet.fontVariationSettings || 'normal'}`,
      `font-variant-caps:${textSet.variantCaps}`,
    ];
    if (blockTextLayout.lineBoxWidth > 0) {
      styles.push(`width:${blockTextLayout.lineBoxWidth}px`);
    }
    const transforms = [];
    if (textSet.rotationDegrees) {
      transforms.push(`rotate(${textSet.rotationDegrees}deg)`);
    }
    if (Math.abs(blockTextFitScale - 1) >= 0.001) {
      transforms.push(`scale(${blockTextFitScale})`);
    }
    if (transforms.length > 0) {
      styles.push(`transform:${transforms.join(' ')}`);
      styles.push('transform-origin:center center');
    }
    return styles.join('; ');
  });
  let textGlyphStyle = $derived.by(() => {
    if (textSet.usesCustomFlow) return '';
    const styles = [];
    if (textSet.isMirrored) {
      styles.push('transform:scaleX(-1)');
      styles.push('transform-origin:center center');
    }
    if (normalizeTextCaseMode(textSet.caseMode) === 'smallcaps') {
      styles.push('font-variant-caps:small-caps');
    }
    if (textFx.shadowValue) styles.push(`text-shadow:${textFx.shadowValue}`);
    return styles.join('; ');
  });
  /**
   * The glyph box's declarations and, when there is only one line, that line's as well.
   *
   * Joined with `'; '` and with the empty fragments dropped, which is the whole point of it being
   * a derived rather than three interpolations in the markup. Writing `"{a} {b}"` in the attribute
   * concatenates two lists that do not end in a semicolon, so the last declaration of one fuses
   * with the first of the next — `width:104px  white-space:pre` — and the CSS parser discards the
   * pair. Both of those are invisible in the server-rendered string a golden baseline reads; only
   * the browser's parse shows the loss.
   */
  // How far a Part effect's halves travel to leave the box: its width (textEffects.js).
  let textGlyphAndLineStyle = $derived([textGlyphStyle, soleLineStyle, `--ce-part-reach:${Math.round(displayW || 0)}px`].filter(Boolean).join('; '));
  // The live words as pieces while a text effect plays on them, per line; null when none does.
  let livePieces = $derived(liveTextEffect && !showBlockTextVisual ? textPiecesFor(svgTextLines, liveTextEffect) : null);
  let ghostPieces = $derived(ghostText && ghostTextEffect && !showBlockTextVisual ? textPiecesFor(ghostText.lines, ghostTextEffect) : null);
  // Text drawn as SVG plays the effect whole, on the drawing.
  let textVisualEffectStyle = $derived(liveTextEffect && (showBlockTextVisual || textSet.usesCustomFlow)
    ? (textPieceStyles({ ...liveTextEffect.effect, stagger: 0 }, [{ text: renderedTextContent, animated: true }],
      { phase: liveTextEffect.phase, seedText: `${core?.id ?? ''}:${liveTextEffect.name}` })[0] ?? '').replace(/display:inline-block;white-space:pre;/, '')
    : '');
  let hasLineDecorations = $derived(
    textFont?.underline === true || textFont?.strikethrough === true || textFont?.overline === true
  );
  let showCustomFlowLineDecorations = $derived(hasLineDecorations && textSet.usesCustomFlow);
  let showBlockLineDecorations = $derived(hasLineDecorations && !textSet.usesCustomFlow);
  let showBlockTextVisual = $derived((!textSet.usesCustomFlow) && (showBlockLineDecorations || textFx.hasEffects || needsVisualTextFill));
  let nativePreviewStyle = $derived.by(() => {
    if (!hasText || textSet.usesCustomFlow) return '';
    return `transform:translate(${contentBox.textOffsetX}px, ${contentBox.textOffsetY}px)`;
  });
  $effect(() => {
    renderedTextContent;
    displayedBlockTextContent;
    textSet.usesCustomFlow;
    showBlockLineDecorations;
    textFont?.family;
    textFont?.size;
    textFont?.weightValue;
    textFont?.style;
    textFont?.wordSpacing;
    textFont?.letterSpacing;
    textPosition?.justification;
    textSet.flowAngle;
    textSet.wrapMode;
    textSet.paragraphMode;
    textMeasureMaxWidth;
    textSet.overflowMode;
    textSet.maxLines;
    textSet.fitMode;
    textSet.lineHeightMultiplier;
    contentBox.textOffsetX;
    contentBox.textOffsetY;
    textMeasureMaxWidth;
    displayW;
    displayH;

    if (textSet.usesCustomFlow) {
      domTextGlyphSize = { width: 0, height: 0 };
      domGlyphCharacterRects = [];
      return;
    }

    if (!textGlyphElement || !controlContentElement) return;

    // Reads only. Every control's measure runs before any control's commit — see
    // utils/batchedElementMetrics.js for why that matters at 413 controls.
    const measure = () => {
      const size = {
        width: textGlyphElement.offsetWidth ?? 0,
        height: textGlyphElement.offsetHeight ?? 0,
      };

      if (!showBlockLineDecorations) return { size, rects: null };

      const range = document.createRange();
      const nextRects = [];
      const contentRect = controlContentElement.getBoundingClientRect();
      const walker = document.createTreeWalker(textGlyphElement, NodeFilter.SHOW_TEXT);
      let textNode = walker.nextNode();

      while (textNode) {
        const content = textNode.textContent ?? '';
        for (let i = 0; i < content.length; i += 1) {
          const char = content[i];
          if (char === '\n' || char === '\u200B' || /\s/.test(char)) continue;

          range.setStart(textNode, i);
          range.setEnd(textNode, i + 1);

          for (const rect of Array.from(range.getClientRects())) {
            if (rect.width <= 0 || rect.height <= 0) continue;
            nextRects.push({
              char,
              left: rect.left - contentRect.left,
              right: rect.right - contentRect.left,
              top: rect.top - contentRect.top,
              bottom: rect.bottom - contentRect.top,
            });
          }
        }

        textNode = walker.nextNode();
      }

      return { size, rects: nextRects };
    };

    // Writes only.
    const commit = ({ size, rects }) => {
      domTextGlyphSize = size;
      if (rects === null) {
        if (domGlyphCharacterRects.length > 0) domGlyphCharacterRects = [];
        return;
      }
      domGlyphCharacterRects = rects;
    };

    // No separate requestAnimationFrame: observing an element delivers an initial callback, which
    // is the first measurement. The old code did both, so every control measured twice on mount.
    return observeElementMetrics({
      targets: showBlockLineDecorations ? [textGlyphElement, controlContentElement] : [textGlyphElement],
      measure,
      commit,
    });
  });
  $effect(() => {
    hasText;
    showBlockLineDecorations;
    displayW;
    displayH;
    textGlyphSize;
    glyphCharacterRects;
    textAxisCenter.x;
    textAxisCenter.y;
    textSet.rotationDegrees;
    textFont?.family;
    textFont?.weightValue;
    textFont?.weight;
    textFont?.style;
    textFont?.size;
    textFont?.wordSpacing;
    textFont?.underline;
    textFont?.underlineOffset;
    textFont?.underlineThickness;
    textFont?.underlineColour;
    textFont?.underlineInsetLeft;
    textFont?.underlineInsetRight;
    textFont?.underlineGap;
    textFont?.underlineLayer;
    textFont?.strikethrough;
    textFont?.strikethroughOffset;
    textFont?.strikethroughThickness;
    textFont?.strikethroughColour;
    textFont?.strikethroughInsetLeft;
    textFont?.strikethroughInsetRight;
    textFont?.strikethroughGap;
    textFont?.strikethroughLayer;
    textFont?.overline;
    textFont?.overlineOffset;
    textFont?.overlineThickness;
    textFont?.overlineColour;
    textFont?.overlineInsetLeft;
    textFont?.overlineInsetRight;
    textFont?.overlineGap;
    textFont?.overlineLayer;
    textFill?.colour;
    displayedBlockTextContent;
    textSet.lineHeightMultiplier;
    textSet.wrapMode;
    textSet.paragraphMode;
    textMeasureMaxWidth;
    textSet.overflowMode;
    textSet.maxLines;
    textSet.fitMode;
    lineCanvasBackElement;
    lineCanvasFrontElement;

    if (!showBlockLineDecorations) return;

    const frame = requestAnimationFrame(() => {
      renderLineLayerCanvas(lineCanvasBackElement, 'back');
      renderLineLayerCanvas(lineCanvasFrontElement, 'front');
    });

    return () => cancelAnimationFrame(frame);
  });
  // The library first, then the icons the open panel carries with it (utils/documentIcons.js) — a
  // shared panel or the exported player has the picture even where the library does not.
  let resolvedStoredIcon = $derived(resolveIcon(icon, $storedIcons, $documentIcons));
  // --- The choice group (RadioButtonGroup). utils/choiceGroupLayout.js places its options,
  // utils/choiceGroupStyle.js resolves each one in its own states, ChoiceGroup.svelte draws them
  // (docs/design/choice-group.md). Hover, press and keyboard focus are an option's, named in the
  // session by Preview (choiceHover, choicePressed, choiceFocus); the Segments tab can preview a
  // state on the options it targets.
  let choiceStyle = $derived(isRadioGroupControl ? choiceStyleOf(sourceBehavior) : '');
  let choiceMulti = $derived(choiceSelectionMode(sourceBehavior) === 'multi');
  let sourceContentLayout = $derived(getSection(resolvedSourceControl, 'ContentLayout') ?? contentLayout);
  let choicePreviewState = $derived(String(valueSection?.__segmentPreviewState ?? '').trim());
  let choiceEditTargets = $derived(
    isRadioGroupControl && $segmentEditScope?.mode === 'segments'
      ? normalizeSegmentTargetIds(sourceValueSection, $segmentEditScope.segmentIds ?? [])
      : []
  );
  let choicePreviewsChoice = $derived(!!choicePreviewState && (
    ['selected', 'checked'].includes(choicePreviewState.toLowerCase())
    || sourceStatesSection?._children?.[choicePreviewState]?.when?.checked === true
  ));
  let choiceSelected = $derived.by(() => {
    if (!isRadioGroupControl) return new Set();
    if (choicePreviewsChoice && choiceEditTargets.length > 0) {
      return selectedChoiceKeys(valueRows, sourceBehavior, { forceRowIds: choiceEditTargets });
    }
    const raw = interactionRuntime?.signals?.valueRaw;
    const values = Array.isArray(raw) ? raw : (raw === undefined || raw === null || raw === '' ? [] : [raw]);
    const selected = new Set(values.map((value) => String(value).trim()));
    if (selected.size > 0 || previewSession?.valueOverrideEnabled === true) {
      return choiceMulti || selected.size <= 1 ? selected : new Set([selected.values().next().value]);
    }
    return selectedChoiceKeys(valueRows, sourceBehavior);
  });
  let choiceHoverKey = $derived(previewSession?.hover === true ? String(previewSession?.choiceHover ?? '') : '');
  let choicePressedKey = $derived(previewSession?.pressed === true ? String(previewSession?.choicePressed ?? '') : '');
  let choiceFocusKey = $derived(previewSession?.focused === true && previewSession?.inputModality === 'keyboard'
    ? String(previewSession?.choiceFocus ?? '') : '');
  let choicePalette = $derived.by(() => {
    if (!isRadioGroupControl) return null;
    const colour = (token) => resolveColourValue(token, controlSet ?? undefined);
    // The thumb: the set's "on" body, unless that is the face's own colour, as in a fifth of the
    // built-in sets; then its accent, its fill, its focus colour, whichever stands out.
    const thumb = standsOutFrom(sourceBackground?._children?.Fill?.colour,
      ['{surface.checked}', '{accent}', '{control.fill}', '{accent.hot}'].map(colour));
    return { panelText: colour('{text.primary}'), mutedText: colour('{text.muted}'), accent: colour('{accent}'), thumb, focus: colour('{accent.hot}'), panel: colour('{panel.surface}') };
  });
  /** One option resolved in its own states (utils/choiceGroupStyle.js), with these flags. */
  function resolveChoice(row, flags, previewed = false) {
    return resolveChoiceOption({
      style: choiceStyle, row, flags, inset: numberOr(sourceContentLayout?.paddingTop, 2),
      background: sourceBackground, text: sourceText, contentLayout: sourceContentLayout,
      valueSection: sourceValueSection, statesSection: sourceStatesSection,
      signals: interactionRuntime?.signals ?? {}, palette: choicePalette,
      previewState: previewed ? choicePreviewState : '',
    });
  }
  let choiceOptions = $derived.by(() => {
    if (!isRadioGroupControl) return [];
    return choiceRows(valueRows).map((row, index) => {
      const key = choiceKey(row, index);
      const rowId = String(row?.id ?? '');
      const flags = {
        selected: choiceSelected.has(key) || choiceSelected.has(rowId),
        hover: choiceHoverKey === key,
        pressed: choicePressedKey === key,
        focused: choiceFocusKey === key,
        // Another option is under the pointer (a state about it dims the rest: Spotlight).
        peerHover: choiceHoverKey !== '' && choiceHoverKey !== key,
      };
      const previewed = choicePreviewState && !choicePreviewsChoice
        && (choiceEditTargets.length === 0 || choiceEditTargets.includes(rowId));
      return {
        key,
        rowId,
        row,
        flags,
        label: String(row?.displayText ?? row?.internalValue ?? row?.id ?? `Option ${index + 1}`),
        resolved: resolveChoice(row, flags, previewed),
      };
    });
  });
  let choiceLayout = $derived.by(() => {
    if (!isRadioGroupControl) return null;
    const first = choiceOptions[0]?.resolved;
    const indicator = first?.indicatorOuter?.visible
      ? first.indicatorOuter.width
      : (choiceStyle !== 'tab' && first?.indicatorInner?.visible ? first.indicatorInner.width : 0);
    return choiceGroupLayout({
      style: choiceStyle,
      behavior: sourceBehavior,
      valueRows,
      width: displayW,
      height: displayH,
      padding: {
        top: sourceContentLayout?.paddingTop, right: sourceContentLayout?.paddingRight,
        bottom: sourceContentLayout?.paddingBottom, left: sourceContentLayout?.paddingLeft,
      },
      gap: sourceContentLayout?.gap,
      labelWidths: choiceOptions.map((option) => measureChoiceLabel(option.label, option.resolved.label)),
      indicator,
      indicatorGap: first?.whole?.indicatorGap ?? 6,
    });
  });
  // --- Its options as parts (choiceGroupLayout.js CHOICE_PARTS, utils/choiceGroupMotion.js) ------
  // Which parts anything COULD play on: a part with something on it is drawn ready to move, the
  // thumb on a layer of its own. Outside Preview nothing plays, and the group draws as it always did.
  let choiceAnimated = $derived(isRadioGroupControl && keyframeEntries.length + (interactionRuntime?.transitions?.partTransitions?.size ?? 0) > 0
    ? animatedParts({ partTransitions: interactionRuntime?.transitions?.partTransitions, keyframeEntries })
    : NO_CHOICE_PARTS);
  let choiceChosenIndex = $derived(choiceOptions.findIndex((option) => option.flags.selected));
  // The options' and the thumb's timings: what COULD play on them, not what changed this frame. The
  // pointer going from one option to the next changes no state of the control's, and a move of the
  // thumb is a new choice whatever made it (the hand, a script, the synth).
  let choiceTimings = $derived(isRadioGroupControl ? (interactionRuntime?.transitions?.partTransitions ?? null) : null);
  let choiceThumbOn = $derived(!choiceMulti && choiceAnimated.has('thumb') && choiceChosenIndex >= 0);

  /** The colour frames on several parts at once, channel by channel; null when there are none. */
  function joinedChannels(...all) {
    const present = all.filter(Boolean);
    if (!present.length) return null;
    return Object.fromEntries(['paint', 'shape', 'stroke', 'text', 'gradient', 'image'].map((channel) => [channel, present.flatMap((lists) => lists[channel] ?? [])]));
  }
  /**
   * What moves one option, its face and its words together: where it stands among the options (a
   * staggered animation reads it, utils/optionStagger.js), its own scale and opacity as its states
   * set them, eased on `Parts.option`'s transition, and what plays on every option and on the chosen
   * one. Its colour frames are set only where some are played, so the control's own still reach it.
   */
  function choiceMotionCss(index, option, count) {
    const chosen = option.flags.selected;
    const moves = [...(activeKeyframes?.parts?.get?.('option') ?? []), ...(chosen ? (activeKeyframes?.parts?.get?.('chosen') ?? []) : [])];
    const colours = joinedChannels(keyframeColours?.get?.('option'), chosen ? keyframeColours?.get?.('chosen') : null);
    const bucket = choiceTimings?.get?.('option') ?? null;
    const motion = option.resolved.motion;
    return [
      optionRankVars(index, count, choiceChosenIndex),
      motion.scale !== 1 || motion.opacity !== 1 ? `scale:${motion.scale};opacity:${motion.opacity};` : '',
      bucket ? transitionDeclaration({ transform: bucket.transform ?? null, opacity: bucket.opacity ?? null, size: null, colour: null }, { target: 'root' }) : '',
      animationDeclaration(moves),
      colours ? colourVariables(colours) : '',
    ].join('');
  }
  /** One option's words: their scale and motion, their colour frames, and a text effect's pieces. */
  function choiceLabelPlay(option) {
    const chosen = option.flags.selected;
    const moves = [...(activeKeyframes?.parts?.get?.('optionLabel') ?? []), ...(chosen ? (activeKeyframes?.parts?.get?.('chosenLabel') ?? []) : [])];
    const colours = joinedChannels(keyframeColours?.get?.('optionLabel'), chosen ? keyframeColours?.get?.('chosenLabel') : null);
    const bucket = choiceTimings?.get?.('optionLabel') ?? null;
    const scale = option.resolved.motion.labelScale;
    const words = (chosen ? activeKeyframes?.texts?.get?.('chosenLabel')?.at(-1) : null) ?? activeKeyframes?.texts?.get?.('optionLabel')?.at(-1) ?? null;
    const outer = [
      scale !== 1 ? `scale:${scale};` : '',
      bucket ? transitionDeclaration({ transform: bucket.transform ?? null, opacity: bucket.opacity ?? null, size: null, colour: null }, { target: 'root' }) : '',
      animationDeclaration(moves),
      colours ? colourVariables(colours) : '',
    ].join('');
    let pieces = null;
    if (words) {
      const cut = splitText(option.label, words.effect.split);
      const styles = textPieceStyles(words.effect, cut, { phase: words.phase, seedText: `${core?.id ?? ''}:${option.key}:${words.name}`, at: words.at ?? null });
      pieces = cut.map((piece, k) => ({ text: piece.text, style: styles[k] }));
    }
    return { outer, colours: !!colours, pieces };
  }

  let choiceItems = $derived((choiceLayout?.items ?? []).map((item, index, all) => {
    const option = choiceOptions[index];
    return {
      key: item.key,
      id: `${svgIdSeed}-choice-${index}`,
      label: option.label,
      left: item.left,
      top: item.top,
      width: item.width,
      height: item.height,
      padX: option.resolved.whole.paddingX ?? item.padX,
      selected: option.flags.selected,
      focused: option.flags.focused,
      editTarget: choiceEditTargets.includes(option.rowId),
      resolved: option.resolved,
      // Its mark is the thumb's, drawn apart where it can travel.
      thumbbed: choiceThumbOn && option.flags.selected,
      // And under the thumb it keeps its face as it is when not chosen, so a key stays a key while
      // the colour travels to it (a strip's options have none: there the thumb is all there is).
      restingBody: choiceThumbOn && option.flags.selected ? (resolveChoice(option.row, { ...option.flags, selected: false }).body ?? null) : null,
      motion: choiceMotionCss(index, option, all.length),
      words: choiceLabelPlay(option),
    };
  }));

  // The thumb: the chosen option's mark in its chosen look alone (the pointer over it is the
  // option's business), where it stands now, the way it last went, and its timing.
  const playerSettling = getContext('playerSettling');
  let lastThumbBox = null;
  let lastThumbDirection = 1;
  let choiceThumb = $derived.by(() => {
    if (!choiceThumbOn) return null;
    const item = choiceItems[choiceChosenIndex];
    const option = choiceOptions[choiceChosenIndex];
    if (!item || !option) return null;
    const orientation = choiceOrientation(sourceBehavior);
    const resolved = resolveChoice(option.row, { selected: true });
    const box = thumbBox(choiceStyle, orientation, item, resolved);
    if (!box) return null;
    const direction = thumbDirection(lastThumbBox, box, orientation);
    if (direction !== 0) lastThumbDirection = direction;
    lastThumbBox = box;
    const bucket = choiceTimings?.get?.('thumb') ?? null;
    const colours = keyframeColours?.get?.('thumb') ?? null;
    return {
      box,
      resolved,
      edges: thumbEdges(box, displayW, displayH),
      // Sample at the move. Ending startup must not start a transition of its own.
      timing: untrack(() => playerSettling?.()) ? '' : thumbTransition(bucket, lastThumbDirection, orientation),
      moves: animationDeclaration(activeKeyframes?.parts?.get?.('thumb') ?? null),
      colours: colours ? colourVariables(colours) : '',
    };
  });
  // A divider is hidden beside an option drawing a body of its own (the thumb, a hover): it would
  // cut into it. Hairlines are the label's ink, faint, so they read on whatever the frame is.
  let choiceDividers = $derived.by(() => {
    const painted = new Set(choiceItems.filter((item) => item.resolved.body).map((item) => item.key));
    return (choiceLayout?.dividers ?? []).map((divider) => ({ ...divider, hidden: divider.between.some((key) => painted.has(key)) }));
  });
  let choiceInk = $derived(choiceOptions.find((option) => !option.flags.selected)?.resolved.label.colour ?? 'FFFFFFFF');
  let choiceBaseline = $derived.by(() => {
    if (choiceStyle !== 'tab' || !choiceLayout?.items.length) return null;
    const left = numberOr(sourceContentLayout?.paddingLeft, 0);
    const vertical = choiceOrientation(sourceBehavior) === 'vertical';
    const right = displayW - numberOr(sourceContentLayout?.paddingRight, 0);
    const bottom = displayH - numberOr(sourceContentLayout?.paddingBottom, 0);
    const top = numberOr(sourceContentLayout?.paddingTop, 0);
    return vertical
      ? { left, top, width: 1, height: Math.max(0, bottom - top), colour: fadedCss(choicePalette?.mutedText ?? choiceInk, 0.45) }
      : { left, top: bottom - 1, width: Math.max(0, right - left), height: 1, colour: fadedCss(choicePalette?.mutedText ?? choiceInk, 0.45) };
  });
  let choiceActiveId = $derived(
    (choiceItems.find((item) => item.focused) ?? choiceItems.find((item) => item.selected))?.id
  );
  function fadedCss(hex, alpha) {
    const { r, g, b, a } = parseHexColor(hex);
    return rgbaColor({ r, g, b, a: a * alpha });
  }
  let hasIcon = $derived(!hasAnatomy && !isRadioGroupControl && !!resolvedStoredIcon?.dataUrl && icon?.source !== 'none' && contentLayoutMode !== 'text_only');
  // An XY pad redraws itself every frame while it moves, and WebKitGTK re-ran its set's shadows and
  // bevel over all of it each time (13 frames a second for three of them). What it draws is its pad,
  // on its background if it has one, and no text, so the shadows are cast from a still silhouette of
  // those instead (utils/shadowCast.js; null keeps the filter: a translucent pad, an icon, a blur).
  let castShape = $derived(ownRenderer === 'VectorJoystick' && !hasAnatomy && !hasIcon
    ? shadowCastShape({ background, own: joystickSilhouette(renderControl, displayW, displayH), width: displayW, height: displayH, filtered: /blur\(/.test(filterCSS) })
    // A step sequencer redraws itself as it plays, a pitch or mod wheel (or a touch strip) as it
    // moves, drum pads as they are struck, a crossfader as its handle moves, a chord pad, an
    // arpeggiator and a note ribbon as they play, a transport as its clock runs, a matrix as its
    // routes pulse, a looper as its loop goes round, a macro as its knob turns, and a Turing machine as
    // its head steps, a recorder as its playhead plays, an orbit as it turns, a kinetic as its ball
    // flies, a constellation as its probe moves, a timbre pad as its puck moves, a router as its input
    // moves, a phrase as its head plays, a setlist as its scene changes, a harmoniser as its chords
    // sound, a splitter as its notes route, a constraint as its bars move, a numpad as its keys are
    // pressed, and a panic button as it waits and fires, the same way. Their own drawing is no one shape (cells and names; a
    // wheel, and its rail, lamp and LEDs beside it; pads; a groove, a handle and its words), so only an
    // opaque background gives them a silhouette: the wheel panels drew 6 frames a second in WebKitGTK
    // with their sets' shadows filtered live, 52 without.
    : ['StepSequencer', 'Ribbon', 'DrumPads', 'Crossfader', 'ChordPad', 'Arp', 'NoteRibbon', 'Transport', 'Matrix', 'Looper', 'Macro', 'Turing', 'Recorder', 'Orbit', 'Kinetic', 'Constellation', 'Timbre', 'Router', 'Phrase', 'Setlist', 'Harmoniser', 'SplitZone', 'Constraint', 'Numpad', 'Panic'].includes(ownRenderer) && !hasAnatomy && !hasIcon
      ? shadowCastShape({ background, own: null, width: displayW, height: displayH, filtered: /blur\(/.test(filterCSS) })
      : null);
  let iconIsTinted = $derived(usesIconTint(icon?.tint));
  // Where the icon sits and how it is drawn: editor/iconLook.js, which a component's icon layer
  // draws with too.
  let iconContainerStyle = $derived.by(() => {
    if (!hasIcon) return '';
    const box = iconPlacement(contentLayout, contentBox, contentLayoutMode, icon, displayW, displayH);
    return [
      `left:${box.left}px`,
      `top:${box.top}px`,
      `width:${box.size}px`,
      `height:${box.size}px`,
      `z-index:${box.zIndex}`,
    ].join('; ');
  });
  let iconStyle = $derived(iconImageStyle(icon));
  let iconTintStyle = $derived(buildIconTintStyle(
    icon?.tint,
    resolvedStoredIcon?.dataUrl,
    icon?.fit,
  ));

  // The style a layer of SVG-drawn text wants, block or custom flow alike: the font, and the blur
  // of the layers that have one.
  function svgTextStyleFor(key) {
    return withFilter(svgTextMaskStyle, key === 'reflection' ? textFx.reflectionFilterValue
      : key === 'softShadow' ? textFx.softShadowFilterValue
      : key === 'innerGlow' ? textFx.innerGlowFilterValue
      : '');
  }

</script>

<!-- svelte-ignore a11y_no_static_element_interactions -->
<!-- svelte-ignore a11y_no_noninteractive_tabindex -->
<div
  bind:this={rootElement}
  class="canvas-control"
  class:stacks-alone={stacksAlone}
  class:embedded
  data-control-id={embedded ? undefined : core?.id}
  class:selected={editorInteractionEnabled && isSelected && !panelLocked}
  class:key-object={editorInteractionEnabled && isKeyObject && !panelLocked}
  class:hidden-component={!isVisible}
  class:locked={editorInteractionEnabled && isEditorLocked}
  class:lock-click-through={editorInteractionEnabled && isLocked}
  class:editor-draggable={editorInteractionEnabled && !isEditorLocked && !inlineTextEditing}
  class:dragging={isDragging && dragEngaged}
  class:custom-component-hint={editorInteractionEnabled && isCustomComponent && !panelLocked}
  class:preview-surface={!editorInteractionEnabled}
  class:drop-target={isDropTargetHighlighted}
  class:preview-interactive={previewInteractive}
  class:preview-disabled={previewInteractive && previewAriaDisabled === true}
  class:preview-keyboard-focus={previewInteractive && previewKeyboardFocus}
  class:preview-highlighted={previewInteractive && previewHighlighted}
  class:device-drop-compatible={deviceDropStatus === 'compatible'}
  class:device-drop-warning={deviceDropStatus === 'warning'}
  class:device-drop-incompatible={deviceDropStatus === 'incompatible'}
  class:mouse-transparent={mouseBlocksPointer}
  class:mouse-focus-outline={mouseFocusOutline}
  class:carries-knobs={carriesKnobs}
  style="left:{displayX}px; top:{displayY}px; width:{displayW}px; height:{displayH}px; opacity:{renderOpacity}; --inv-scale:{1 / (scale || 1)}; {layerTint ? `--layer-tint:${layerTint};` : ''} {canvasTransformCSS} {rootTransitionCSS} {rootKeyframeCSS} {rootColourCSS} {blendCSS} {mouseCursorCSS} {mouseClipCSS} {mouseRaiseCSS}"
  onmousedown={editorInteractionEnabled ? handleMouseDown : undefined}
  ondblclick={editorInteractionEnabled ? handleDoubleClick : undefined}
  ondragover={editorInteractionEnabled ? handleDeviceParameterDragOver : undefined}
  ondrop={editorInteractionEnabled ? handleDeviceParameterDrop : undefined}
  onpointerenter={previewInteractive ? onpreviewpointerenter : undefined}
  onpointerleave={previewInteractive ? onpreviewpointerleave : undefined}
  onpointermove={previewInteractive ? onpreviewpointermove : undefined}
  onpointerdown={previewInteractive ? handleMouseSectionPointerDown : undefined}
  onwheel={previewInteractive ? onpreviewwheel : undefined}
  onfocus={previewInteractive ? onpreviewfocus : undefined}
  onblur={previewInteractive ? onpreviewblur : undefined}
  onkeydown={previewInteractive ? onpreviewkeydown : undefined}
  onkeyup={previewInteractive ? onpreviewkeyup : undefined}
  title={inPreview && previewTooltip ? previewTooltip : undefined}
  role={previewInteractive && previewRole ? previewRole
    : (inPreview && previewImageRole ? 'img' : undefined)}
  data-preview-role={previewInteractive ? (previewRole || '') : undefined}
  aria-roledescription={previewInteractive && previewRole ? previewRoleDescription : undefined}
  data-editing={previewInteractive && previewEditing ? '' : undefined}
  tabindex={previewInteractive && !isListboxControl ? effectiveTabIndex : undefined}
  aria-label={previewInteractive || (inPreview && previewImageRole) ? previewAriaLabel : undefined}
  aria-disabled={previewInteractive ? previewAriaDisabled : undefined}
  aria-checked={previewInteractive ? previewAriaChecked : undefined}
  aria-activedescendant={previewInteractive && isRadioGroupControl ? choiceActiveId : undefined}
  aria-orientation={previewInteractive && isRadioGroupControl ? choiceOrientation(sourceBehavior) : undefined}
  aria-expanded={previewInteractive ? previewAriaExpanded : undefined}
  aria-haspopup={previewInteractive ? previewAriaHasPopup : undefined}
  aria-valuenow={previewInteractive ? previewAriaValueNow : undefined}
  aria-valuemin={previewInteractive ? previewAriaValueMin : undefined}
  aria-valuemax={previewInteractive ? previewAriaValueMax : undefined}
  aria-valuetext={previewInteractive ? previewAriaValueText : undefined}
>
  {#if activeKeyframes?.rules}
    <!-- The @keyframes this control's playing animations need. Built from numbers and a hash only
         (utils/keyframeAnimation.js), never from text in the document, so there is nothing to escape. -->
    {@html `<style>${activeKeyframes.rules}</style>`}
  {/if}
  <EffectSurface effects={hasAnatomy ? null : effects} width={displayW} height={displayH} shadowsOnly target="component" {castShape}>
  {#if separateBackground && !hasAnatomy}
    <div class="control-background" style={filterCSS}>
      <BackgroundRenderer {background} width={displayW} height={displayH} reducedMotion={patternsStill} patternAnimations={activeKeyframes?.patterns ?? null} patternTiming={activeTransitions?.rootTransitions?.get?.('colour') ?? null} {imageMoves} />
    </div>
  {/if}
  <div bind:this={controlContentElement} class="control-content" class:labels-hang={labelsHang || (tiLive && (tiMotion.focusRing || tiMotion.floatLabel)) || (spinnerLive && spinnerMotion.deltaThrown)} class:absorbs-fill={!hasAnatomy && !!absorbedFillCSS} class:absorbs-gradient={!hasAnatomy && absorbedGradient} class:img-own={imageLive} style="{filterCSS} {hasAnatomy ? '' : (absorbedFillCSS ?? '')}{imageLive && imageTilt ? ` transform: ${imageTilt};` : ''}">
    {#if imageLive}
      <ImageMotion
        motion={imageMotion}
        fillCSS={background ? plainFillCSS(background, displayW, displayH) : ''}
        fxLive={!$systemReducedMotion}
        demoAllowed={imageSection?.__testSignals !== false}
        bind:tilt={imageTilt}
      />
    {/if}
    {#if hasAnatomy}
      <ControlAnatomy control={renderControl} runtime={interactionRuntime} {drawnValue} width={displayW} height={displayH} checked={interactionRuntime ? lampLit : behavior?.defaultValue === true} label={rawTextContent} captionShown={captionShownByLabel} partTexts={activeKeyframes?.texts ?? null}
        partAnimations={activeKeyframes?.parts ?? null} partColours={anatomyColours} partTransitions={activeTransitions?.partTransitions ?? null} />
    {/if}
    {#if background && !separateBackground && !hasAnatomy}
      <BackgroundRenderer {background} width={displayW} height={displayH} absorbFill={!!absorbedFillCSS} reducedMotion={patternsStill} patternAnimations={activeKeyframes?.patterns ?? null} patternTiming={activeTransitions?.rootTransitions?.get?.('colour') ?? null} {imageMoves} />
    {/if}

    {#if ownRenderer === 'LcdDisplay'}
      {#if renderControl?._children?.Display?.parameterEditor}
      <ParameterStatusEditor model={previewParameterEditor ?? parameterStatusDesignModel(allControls)} control={renderControl} {allControls} width={displayW} height={displayH} />
      {:else}
      <LcdDisplayRenderer control={renderControl} allControls={allControls} width={displayW} height={displayH} live={previewSessionOverride != null} />
      {/if}
    {:else if ownRenderer === 'Meter' && !hasAnatomy}
      <MeterRenderer control={renderControl} width={displayW} height={displayH} {drawnValue}
        partAnimations={activeKeyframes?.parts ?? null} partColours={keyframeColours} live={previewSessionOverride != null} />
    {:else if ownRenderer === 'Shape'}
      <ShapeRenderer control={renderControl} width={displayW} height={displayH} live={previewSessionOverride != null} />
    {:else if ownRenderer === 'Keyboard'}
      <KeyboardRenderer
        control={renderControl}
        width={displayW}
        height={displayH}
        held={previewSession?.keyboardHeld ?? []}
        partAnimations={activeKeyframes?.parts ?? null}
        partColours={keyframeColours}
      />
    {:else if ownRenderer === 'StepSequencer'}
      <StepSequencerRenderer control={renderControl} width={displayW} height={displayH} live={previewSessionOverride != null} />
    {:else if ownRenderer === 'MenuBar'}
      <MenuBarRenderer control={renderControl} width={displayW} height={displayH}
        open={previewMenuBar?.open ?? ''} lit={(menuBarLive && menuBarDemoLit) || (previewMenuBar?.lit ?? '')} states={previewMenuBar?.states ?? null} />
    {:else if ownRenderer === 'TabContainer'}
      <TabContainerRenderer control={renderControl} width={displayW} height={displayH} />
    {:else if ownRenderer === 'ScrollArea'}
      <ScrollAreaRenderer
        control={renderControl}
        width={displayW}
        height={displayH}
        offset={scrollLive && scrollDrawn ? scrollDrawn : (previewSession?.scrollOffset ?? null)}
      />
    {:else if ownRenderer === 'Envelope'}
      <EnvelopeRenderer control={renderControl} width={displayW} height={displayH} activeIndex={previewSession?.envActiveIndex ?? -1} live={previewSessionOverride != null} />
    {:else if ownRenderer === 'Matrix'}
      <MatrixRenderer control={renderControl} width={displayW} height={displayH} activeCell={previewSession?.matrixActiveCell ?? null} live={previewSessionOverride != null} />
    {:else if ownRenderer === 'CurveDisplay'}
      <CurveDisplayRenderer control={renderControl} width={displayW} height={displayH} live={previewSessionOverride != null} />
    {:else if ownRenderer === 'VectorJoystick'}
      <JoystickRenderer control={renderControl} width={displayW} height={displayH} live={previewSessionOverride != null} />
    {:else if ownRenderer === 'Numpad'}
      <NumpadRenderer control={renderControl} width={displayW} height={displayH} live={previewSessionOverride != null} />
    {:else if ownRenderer === 'Crossfader'}
      <CrossfaderRenderer control={renderControl} width={displayW} height={displayH} live={previewSessionOverride != null} />
    {:else if ownRenderer === 'Ribbon'}
      <RibbonRenderer control={renderControl} width={displayW} height={displayH} live={previewSessionOverride != null} />
    {:else if ownRenderer === 'Macro'}
      {#if macroKnobRing}
        <div class="macro-knob-ring" style={macroKnobRing} aria-hidden="true"></div>
      {/if}
      {#if macroKnob}
        <CanvasControlNested
          control={macroKnob}
          {scale}
          embedded
          editorInteractionEnabled={false}
          interactionRuntimeOverride={macroKnobState}
          allControls={macroKnobList}
          panelWidth={displayW}
          panelHeight={displayH}
          renderIdNamespace={`${svgIdSeed}-knob`}
        />
      {/if}
      <MacroRenderer control={renderControl} width={displayW} height={displayH} dragging={previewSession?.dragging === true} idPrefix={svgIdSeed} series={seriesPalette} tone={instrumentTone} ownKnob={!macroKnob} {drawnValue} live={previewSessionOverride != null} bind:demoValue={macroDemoValue} />
    {:else if ownRenderer === 'Orbit'}
      <OrbitRenderer control={renderControl} width={displayW} height={displayH} series={seriesPalette} live={previewSessionOverride != null} />
    {:else if ownRenderer === 'Looper'}
      <LooperRenderer control={renderControl} width={displayW} height={displayH} tone={instrumentTone} live={previewSessionOverride != null} />
    {:else if ownRenderer === 'Router'}
      <RouterRenderer control={renderControl} width={displayW} height={displayH} tone={instrumentTone} live={previewSessionOverride != null} />
    {:else if ownRenderer === 'Timbre'}
      <TimbreRenderer control={renderControl} width={displayW} height={displayH} idSeed={svgIdSeed} series={seriesPalette} tone={instrumentTone} live={previewSessionOverride != null} />
    {:else if ownRenderer === 'Turing'}
      <TuringRenderer control={renderControl} width={displayW} height={displayH} live={previewSessionOverride != null} />
    {:else if ownRenderer === 'Kinetic'}
      <KineticRenderer control={renderControl} width={displayW} height={displayH} tone={instrumentTone} live={previewSessionOverride != null} />
    {:else if ownRenderer === 'Constellation'}
      <ConstellationRenderer control={renderControl} width={displayW} height={displayH} tone={instrumentTone} live={previewSessionOverride != null} />
    {:else if ownRenderer === 'Constraint'}
      <ConstraintRenderer control={renderControl} width={displayW} height={displayH} series={seriesPalette} tone={instrumentTone} live={previewSessionOverride != null} />
    {:else if ownRenderer === 'ChordPad'}
      <ChordPadRenderer control={renderControl} width={displayW} height={displayH} tone={instrumentTone} live={previewSessionOverride != null} />
    {:else if ownRenderer === 'Arp'}
      <ArpRenderer control={renderControl} width={displayW} height={displayH} tone={instrumentTone} live={previewSessionOverride != null} />
    {:else if ownRenderer === 'NoteRibbon'}
      <NoteRibbonRenderer control={renderControl} width={displayW} height={displayH} tone={instrumentTone} live={previewSessionOverride != null} />
    {:else if ownRenderer === 'DrumPads'}
      <DrumPadsRenderer control={renderControl} width={displayW} height={displayH} live={previewSessionOverride != null} />
    {:else if ownRenderer === 'Panic'}
      <PanicRenderer control={renderControl} width={displayW} height={displayH} live={previewSessionOverride != null} />
    {:else if ownRenderer === 'SplitZone'}
      <SplitZoneRenderer control={renderControl} width={displayW} height={displayH} tone={instrumentTone} live={previewSessionOverride != null} />
    {:else if ownRenderer === 'Phrase'}
      <PhraseRenderer control={renderControl} width={displayW} height={displayH} tone={instrumentTone} live={previewSessionOverride != null} />
    {:else if ownRenderer === 'Recorder'}
      <RecorderRenderer control={renderControl} width={displayW} height={displayH} tone={instrumentTone} live={previewSessionOverride != null} />
    {:else if ownRenderer === 'Harmoniser'}
      <HarmoniserRenderer control={renderControl} width={displayW} height={displayH} tone={instrumentTone} live={previewSessionOverride != null} />
    {:else if ownRenderer === 'Setlist'}
      <SetlistRenderer control={renderControl} width={displayW} height={displayH} tone={instrumentTone} live={previewSessionOverride != null} />
    {:else if ownRenderer === 'Transport'}
      <TransportRenderer control={renderControl} width={displayW} height={displayH} tone={instrumentTone} live={previewSessionOverride != null} />
    {/if}

    <!-- ce.draw: whatever a script has drawn on THIS control, painted over its normal content.
         Any control can be drawn on — that is what lets a script put a scope trace over a
         Background or a readout over a Knob without a dedicated canvas component existing. -->
    <ScriptDrawOverlay controlId={core?.id ?? ''} width={displayW} height={displayH} />

    {#if core?.controlType === 'PixelDisplay'}
      <PixelDisplayRenderer
        control={renderControl}
        allControls={allControls}
        width={displayW}
        height={displayH}
        editable={editorInteractionEnabled && isSelected && !isEditorLocked}
        {scale}
        live={previewSessionOverride != null}
      />
    {/if}

    {#if isListboxControl}
      <ListboxRenderer
        control={listboxRenderControl}
        width={displayW}
        height={displayH}
        interactive={previewInteractive}
        tabIndex={previewInteractive ? effectiveTabIndex : undefined}
        ariaLabel={previewAriaLabel}
        ariaDisabled={previewAriaDisabled}
        onfocus={onpreviewfocus}
        onblur={onpreviewblur}
        selectedValue={interactionRuntime?.signals?.valueRaw ?? resolveInteractionContext(listboxRenderControl, appliedPreviewSession).valueRaw}
        selectedValues={listboxMultiSet}
        pendingValue={previewSession?.listboxPending ?? ''}
        nowPlayingValue={listboxNowPlaying}
        focused={previewSession?.focused === true && previewInteractive}
        scrollTop={previewSession?.listboxScrollTop ?? 0}
        hoveredIndex={previewSession?.listboxHoverIndex ?? -1}
        filterText={previewListboxFilter?.value ?? ''}
        live={previewSessionOverride != null}
      />
      {#if previewListboxFilter?.visible && previewInteractive}
        <input
          class="canvas-listbox-filter"
          type="text"
          placeholder="Search…"
          value={previewListboxFilter?.value ?? ''}
          style={`height:${previewListboxFilter?.height ?? 24}px;`}
          oninput={onpreviewlistboxfilter}
          onpointerdown={(event) => event.stopPropagation()}
          onkeydown={(event) => event.stopPropagation()}
          onkeyup={(event) => event.stopPropagation()}
        />
      {/if}
    {/if}

    {#if isTextInput}
      <input
        class="canvas-text-input"
        type="text"
        style={tiStyle}
        value={tiLive && tiDemoText != null ? tiDemoText : tiValue}
        placeholder={tiPlaceholder}
        disabled={previewTextField?.disabled === true}
        readonly={!previewInteractive || previewTextField?.readOnly === true}
        tabindex={previewInteractive ? (previewTextField?.tabIndex ?? 0) : -1}
        oninput={previewInteractive ? (event) => { tiTyped = event.currentTarget.value; tiKeys += 1; onpreviewtextinput?.(event); } : undefined}
        onkeydown={previewInteractive ? onpreviewtextkeydown : undefined}
        onfocus={previewInteractive ? (event) => { tiFocused = true; onpreviewtextfocus?.(event); } : undefined}
        onblur={previewInteractive ? (event) => { tiFocused = false; tiTyped = null; onpreviewtextblur?.(event); } : undefined}
        onpointerdown={previewInteractive ? (event) => event.stopPropagation() : undefined}
      />
      {#if tiLive}
        <TextInputMotion
          motion={tiMotion}
          value={tiValue}
          typed={tiTyped}
          keys={tiKeys}
          focused={tiFocused}
          placeholder={tiPlaceholder}
          fxLive={!$systemReducedMotion}
          demoAllowed={tiSection?.__testSignals !== false}
          ink={cssColor(textFill?.colour ?? 'FFFFFFFF')}
          accent={cssColor(renderControl?._children?.Background?._children?.Border?.colour ?? 'FF5B9BD5')}
          bind:demoText={tiDemoText}
        />
      {/if}
    {/if}

    {#if isSliderControl && !hasAnatomy}
      <SliderFamilyRenderer
        control={renderControl}
        runtime={interactionRuntime}
        clipDrawing={labelsHang}
        {drawnValue}
        width={displayW}
        height={displayH}
        partTransitions={activeTransitions?.partTransitions ?? null}
        partAnimations={activeKeyframes?.parts ?? null}
        partColours={bodyColours}
        partTexts={activeKeyframes?.texts ?? null}
        emits={activeKeyframes?.emits?.length ? activeKeyframes.emits : null}
        debug={interactionDebugEnabled}
      />
    {/if}

    {#if renderedPartEntries.length && !hasAnatomy}
      {#each renderedPartEntries as [partName, part] (partName)}
        <InteractivePartRenderer
          {part}
          {partName}
          parentWidth={displayW}
          parentHeight={displayH}
          transitionBucket={activeTransitions?.partTransitions?.get?.(partName)
            ?? activeTransitions?.partTransitions?.get?.(part?.meta?.booleanInputs?.paintFrom)
            ?? null}
          animationList={activeKeyframes?.parts?.get?.(partName) ?? null}
          textEffect={activeKeyframes?.texts?.get?.(partName)?.at(-1) ?? null}
          patternAnimations={activeKeyframes?.partPatterns?.get?.(partName) ?? null}
          colourChannels={bodyColours ? (bodyColours.get(partName) ?? {}) : null}
          fadeHidden={fadeableParts.has(partName)}
          debug={interactionDebugEnabled}
          editableInput={editableInputForPart(part)}
          oneditableinput={editableHandlerForPart(part, 'input')}
          oneditablekeydown={editableHandlerForPart(part, 'keydown')}
          oneditablefocus={editableHandlerForPart(part, 'focus')}
          oneditableblur={editableHandlerForPart(part, 'blur')}
        />
      {/each}
    {/if}
    {#if spinnerLive}
      {@const sb = control?._children?.Behavior}
      <SpinnerMotion
        motion={spinnerMotion}
        range={spinnerRange}
        value={spinnerDemoValues?.value ?? getCurrentRangeValue(sb, previewSession)}
        start={spinnerDemoValues?.start ?? getRangeStartValue(sb, previewSession)}
        end={spinnerDemoValues?.end ?? getRangeEndValue(sb, previewSession)}
        realValue={getCurrentRangeValue(sb, previewSession)}
        realStart={getRangeStartValue(sb, previewSession)}
        realEnd={getRangeEndValue(sb, previewSession)}
        min={getRangeMin(sb)}
        max={getRangeMax(sb)}
        step={getRangeStep(sb)}
        held={previewSession?.pressed === true || previewSession?.dragging === true}
        fxLive={!$systemReducedMotion}
        demoAllowed={spinnerSection?.__testSignals !== false}
        ink={cssColor(textFill?.colour ?? 'FFFFFFFF')}
        accent={cssColor(renderControl?._children?.Background?._children?.Border?.colour ?? 'FF5B9BD5')}
        bind:demoValues={spinnerDemoValues}
      />
    {/if}

    {#if interactionDebugEnabled && interactionDebugSummary}
      <div class="interaction-debug-badge">{interactionDebugSummary}</div>
    {/if}

    {#if showCustomHitZones && customHitZoneEntries.length}
      <div class="custom-hit-zone-overlay">
        {#each customHitZoneEntries as [zoneName, zone] (zoneName)}
          <div
            class="custom-hit-zone"
            class:ring-zone={zone.shape === 'ring' || zone.shape === 'circle'}
            style={customHitZoneStyle(zone)}
            title={`${zoneName}: ${zone.action ?? 'action'} -> ${zone.targetBehavior ?? ''}`}
          ></div>
        {/each}
      </div>
    {/if}

    {#if isRadioGroupControl && choiceItems.length}
      <ChoiceGroup
        style={choiceStyle}
        orientation={choiceOrientation(sourceBehavior)}
        items={choiceItems}
        dividers={choiceDividers}
        dividerColour={fadedCss(choiceInk, 0.3)}
        baseline={choiceBaseline}
        focusColour={cssColor(choicePalette?.focus ?? 'FF5B9BD5')}
        optionRole={choiceMulti ? 'checkbox' : 'radio'}
        interactive={previewInteractive}
        thumb={choiceThumb}
      />
    {/if}

    {#if isComboboxControl}
      <div class="combobox-arrow" class:cb-turned={comboboxLive && comboboxMotion.arrowTurn && previewAriaExpanded === true} class:cb-turns={comboboxLive && comboboxMotion.arrowTurn && !$systemReducedMotion} aria-hidden="true"></div>
      {#if comboboxLive}
        <ComboboxMotion
          motion={comboboxMotion}
          rows={valueRows}
          shown={String(interactionRuntime?.signals?.valueDisplay ?? '')}
          expanded={previewAriaExpanded === true}
          fxLive={!$systemReducedMotion}
          demoAllowed={comboboxSection?.__testSignals !== false}
          ink={cssColor(textFill?.colour ?? 'FFFFFFFF')}
          bind:demoText={comboboxDemoText}
        />
      {/if}
    {/if}

    {#if hasLamp && !hasAnatomy}
      <div class="lamp-indicator" class:lit={lampLit} style={lampStyle} aria-hidden="true">
        {#if batInks}
          <!-- A bat switch in a 10×30 box: the bezel ring at the centre, the lever from the
               pivot to the top when checked and to the bottom when not, a ball on its end. -->
          <svg class="lamp-bat" viewBox="0 0 10 30" width="100%" height="100%" preserveAspectRatio="xMidYMid meet" aria-hidden="true">
            <defs>
              <radialGradient id="bat-ball-{svgIdSeed}" cx="35%" cy="30%" r="70%">
                <stop offset="0" stop-color="#FFFFFF" stop-opacity="0.85" />
                <stop offset="0.45" stop-color={batInks.lever} stop-opacity="0.15" />
                <stop offset="1" stop-color="#000000" stop-opacity="0.35" />
              </radialGradient>
            </defs>
            <circle cx="5" cy="15" r="4.6" fill={batInks.bezel} stroke="rgba(0,0,0,0.45)" stroke-width="0.6" />
            <circle cx="5" cy="15" r="1.8" fill="rgba(0,0,0,0.55)" />
            <line x1="5" y1="15" x2="5" y2={lampLit ? 4.5 : 25.5} stroke="rgba(0,0,0,0.5)" stroke-width="3.4" stroke-linecap="round" transform="translate(0.6 0.8)" />
            <line x1="5" y1="15" x2="5" y2={lampLit ? 4.5 : 25.5} stroke={batInks.lever} stroke-width="2.8" stroke-linecap="round" />
            <circle cx="5" cy={lampLit ? 4 : 26} r="3.4" fill={batInks.lever} stroke="rgba(0,0,0,0.45)" stroke-width="0.5" />
            <circle cx="5" cy={lampLit ? 4 : 26} r="3.4" fill="url(#bat-ball-{svgIdSeed})" />
          </svg>
        {/if}
      </div>
    {/if}

    {#if hasIcon}
      <div class="icon-content" style={iconContainerStyle}>
        {#if iconIsTinted}
          <div class="icon-image icon-image-tinted" style={`${iconStyle}; ${iconTintStyle}`} aria-hidden="true"></div>
        {:else}
          <img class="icon-image" style={iconStyle} src={resolvedStoredIcon.dataUrl} alt="" />
        {/if}
      </div>
    {/if}

    {#if hasText && showBlockLineDecorations}
      {@render blockLineDecorations('back')}
    {/if}

    <!-- Under/strike/overline for block-laid-out text. Rendered twice — once behind the glyphs,
         once in front — so each rule lands on the side its `layer` asks for. -->
    {#snippet blockLineDecorations(layer)}
        <svg class="text-decoration-svg" viewBox={`0 0 ${displayW} ${displayH}`} width={displayW} height={displayH} aria-hidden="true">
          <defs>
            {#if textFont?.underline === true && lineLayerFor('underline', textFont) === layer}
              <mask id={lineMaskId('underline', layer)} maskUnits="userSpaceOnUse" x="0" y="0" width={displayW} height={displayH}>
                <rect x="0" y="0" width={displayW} height={displayH} fill="#fff"></rect>
                <g transform={textSvgBlockTransform}>
                  <g transform={textSvgMirrorTransform}>
                    {#each svgTextLines as line, index}
                      <text
                        x={blockSvgLineXFor(index)}
                        y={svgTextBaseY + (index * svgTextLineHeight)}
                        text-anchor={blockSvgLineAnchorFor(index)}
                        dominant-baseline={svgBlockTextDominantBaseline}
                        fill="#000"
                        stroke="#000"
                        stroke-width={Math.max(0, numberOr(textFont?.underlineGap, 0) * 2)}
                        paint-order="stroke fill"
                        style={blockSvgLineStyleFor(index, svgTextMaskStyle)}
                      >{line}</text>
                    {/each}
                  </g>
                </g>
              </mask>
            {/if}
            {#if textFont?.strikethrough === true && lineLayerFor('strikethrough', textFont) === layer}
              <mask id={lineMaskId('strikethrough', layer)} maskUnits="userSpaceOnUse" x="0" y="0" width={displayW} height={displayH}>
                <rect x="0" y="0" width={displayW} height={displayH} fill="#fff"></rect>
                <g transform={textSvgBlockTransform}>
                  <g transform={textSvgMirrorTransform}>
                    {#each svgTextLines as line, index}
                      <text
                        x={blockSvgLineXFor(index)}
                        y={svgTextBaseY + (index * svgTextLineHeight)}
                        text-anchor={blockSvgLineAnchorFor(index)}
                        dominant-baseline={svgBlockTextDominantBaseline}
                        fill="#000"
                        stroke="#000"
                        stroke-width={Math.max(0, numberOr(textFont?.strikethroughGap, 0) * 2)}
                        paint-order="stroke fill"
                        style={blockSvgLineStyleFor(index, svgTextMaskStyle)}
                      >{line}</text>
                    {/each}
                  </g>
                </g>
              </mask>
            {/if}
            {#if textFont?.overline === true && lineLayerFor('overline', textFont) === layer}
              <mask id={lineMaskId('overline', layer)} maskUnits="userSpaceOnUse" x="0" y="0" width={displayW} height={displayH}>
                <rect x="0" y="0" width={displayW} height={displayH} fill="#fff"></rect>
                <g transform={textSvgBlockTransform}>
                  <g transform={textSvgMirrorTransform}>
                    {#each svgTextLines as line, index}
                      <text
                        x={blockSvgLineXFor(index)}
                        y={svgTextBaseY + (index * svgTextLineHeight)}
                        text-anchor={blockSvgLineAnchorFor(index)}
                        dominant-baseline={svgBlockTextDominantBaseline}
                        fill="#000"
                        stroke="#000"
                        stroke-width={Math.max(0, numberOr(textFont?.overlineGap, 0) * 2)}
                        paint-order="stroke fill"
                        style={blockSvgLineStyleFor(index, svgTextMaskStyle)}
                      >{line}</text>
                    {/each}
                  </g>
                </g>
              </mask>
            {/if}
          </defs>

          <g transform={textSvgBlockTransform}>
            <g transform={textSvgMirrorTransform}>
              {#if textFont?.underline === true && lineLayerFor('underline', textFont) === layer}
                <rect
                  x={lineGeometryFor('underline', textFont, textFill).left}
                  y={lineGeometryFor('underline', textFont, textFill).top}
                  width={Math.max(0, lineGeometryFor('underline', textFont, textFill).right - lineGeometryFor('underline', textFont, textFill).left)}
                  height={lineGeometryFor('underline', textFont, textFill).thickness}
                  fill={lineGeometryFor('underline', textFont, textFill).colour}
                  mask={`url(#${lineMaskId('underline', layer)})`}
                ></rect>
              {/if}
              {#if textFont?.strikethrough === true && lineLayerFor('strikethrough', textFont) === layer}
                <rect
                  x={lineGeometryFor('strikethrough', textFont, textFill).left}
                  y={lineGeometryFor('strikethrough', textFont, textFill).top}
                  width={Math.max(0, lineGeometryFor('strikethrough', textFont, textFill).right - lineGeometryFor('strikethrough', textFont, textFill).left)}
                  height={lineGeometryFor('strikethrough', textFont, textFill).thickness}
                  fill={lineGeometryFor('strikethrough', textFont, textFill).colour}
                  mask={`url(#${lineMaskId('strikethrough', layer)})`}
                ></rect>
              {/if}
              {#if textFont?.overline === true && lineLayerFor('overline', textFont) === layer}
                <rect
                  x={lineGeometryFor('overline', textFont, textFill).left}
                  y={lineGeometryFor('overline', textFont, textFill).top}
                  width={Math.max(0, lineGeometryFor('overline', textFont, textFill).right - lineGeometryFor('overline', textFont, textFill).left)}
                  height={lineGeometryFor('overline', textFont, textFill).thickness}
                  fill={lineGeometryFor('overline', textFont, textFill).colour}
                  mask={`url(#${lineMaskId('overline', layer)})`}
                ></rect>
              {/if}
            </g>
          </g>
        </svg>
    {/snippet}

    <!-- The same rules for custom-flow (path/arc) text, where each decoration is a stroked path. -->
    {#snippet customFlowLineDecorations(layer)}
        <svg class="text-decoration-svg" viewBox={`0 0 ${displayW} ${displayH}`} width={displayW} height={displayH} aria-hidden="true">
          <defs>
            {#if customFlowDecorations.underline?.layer === layer && customFlowDecorations.underline.gap > 0}
              <mask id={customFlowMaskId('underline', layer)} maskUnits="userSpaceOnUse" x="0" y="0" width={displayW} height={displayH}>
                <rect x="0" y="0" width={displayW} height={displayH} fill="#fff"></rect>
                <g transform={textSvgMirrorTransform}>
                  <g transform={customTextTranslateTransform}>
                    {#each customTextLayout.glyphs as glyph}
                      {#if glyph.render}
                        <text
                          x={glyph.x}
                          y={glyph.y}
                          text-anchor="middle"
                          dominant-baseline="middle"
                          fill="#000"
                          stroke="#000"
                          stroke-width={Math.max(0, customFlowDecorations.underline.gap * 2)}
                          paint-order="stroke fill"
                          style={svgTextMaskStyle}
                          transform={glyph.rotation ? `rotate(${glyph.rotation} ${glyph.x} ${glyph.y})` : null}
                        >{glyph.char}</text>
                      {/if}
                    {/each}
                  </g>
                </g>
              </mask>
            {/if}
            {#if customFlowDecorations.strikethrough?.layer === layer && customFlowDecorations.strikethrough.gap > 0}
              <mask id={customFlowMaskId('strikethrough', layer)} maskUnits="userSpaceOnUse" x="0" y="0" width={displayW} height={displayH}>
                <rect x="0" y="0" width={displayW} height={displayH} fill="#fff"></rect>
                <g transform={textSvgMirrorTransform}>
                  <g transform={customTextTranslateTransform}>
                    {#each customTextLayout.glyphs as glyph}
                      {#if glyph.render}
                        <text
                          x={glyph.x}
                          y={glyph.y}
                          text-anchor="middle"
                          dominant-baseline="middle"
                          fill="#000"
                          stroke="#000"
                          stroke-width={Math.max(0, customFlowDecorations.strikethrough.gap * 2)}
                          paint-order="stroke fill"
                          style={svgTextMaskStyle}
                          transform={glyph.rotation ? `rotate(${glyph.rotation} ${glyph.x} ${glyph.y})` : null}
                        >{glyph.char}</text>
                      {/if}
                    {/each}
                  </g>
                </g>
              </mask>
            {/if}
            {#if customFlowDecorations.overline?.layer === layer && customFlowDecorations.overline.gap > 0}
              <mask id={customFlowMaskId('overline', layer)} maskUnits="userSpaceOnUse" x="0" y="0" width={displayW} height={displayH}>
                <rect x="0" y="0" width={displayW} height={displayH} fill="#fff"></rect>
                <g transform={textSvgMirrorTransform}>
                  <g transform={customTextTranslateTransform}>
                    {#each customTextLayout.glyphs as glyph}
                      {#if glyph.render}
                        <text
                          x={glyph.x}
                          y={glyph.y}
                          text-anchor="middle"
                          dominant-baseline="middle"
                          fill="#000"
                          stroke="#000"
                          stroke-width={Math.max(0, customFlowDecorations.overline.gap * 2)}
                          paint-order="stroke fill"
                          style={svgTextMaskStyle}
                          transform={glyph.rotation ? `rotate(${glyph.rotation} ${glyph.x} ${glyph.y})` : null}
                        >{glyph.char}</text>
                      {/if}
                    {/each}
                  </g>
                </g>
              </mask>
            {/if}
          </defs>
          <g transform={textSvgMirrorTransform}>
            <g transform={customTextTranslateTransform}>
              {#if customFlowDecorations.underline?.layer === layer}
                <g mask={customFlowDecorations.underline.gap > 0 ? `url(#${customFlowMaskId('underline', layer)})` : undefined}>
                  {#each customFlowDecorations.underline.paths as pathData}
                    <path
                      d={pathData.d}
                      fill="none"
                      stroke={customFlowDecorations.underline.colour}
                      stroke-width={customFlowDecorations.underline.thickness}
                      stroke-linecap="round"
                      stroke-linejoin="round"
                    ></path>
                  {/each}
                </g>
              {/if}
              {#if customFlowDecorations.strikethrough?.layer === layer}
                <g mask={customFlowDecorations.strikethrough.gap > 0 ? `url(#${customFlowMaskId('strikethrough', layer)})` : undefined}>
                  {#each customFlowDecorations.strikethrough.paths as pathData}
                    <path
                      d={pathData.d}
                      fill="none"
                      stroke={customFlowDecorations.strikethrough.colour}
                      stroke-width={customFlowDecorations.strikethrough.thickness}
                      stroke-linecap="round"
                      stroke-linejoin="round"
                    ></path>
                  {/each}
                </g>
              {/if}
              {#if customFlowDecorations.overline?.layer === layer}
                <g mask={customFlowDecorations.overline.gap > 0 ? `url(#${customFlowMaskId('overline', layer)})` : undefined}>
                  {#each customFlowDecorations.overline.paths as pathData}
                    <path
                      d={pathData.d}
                      fill="none"
                      stroke={customFlowDecorations.overline.colour}
                      stroke-width={customFlowDecorations.overline.thickness}
                      stroke-linecap="round"
                      stroke-linejoin="round"
                    ></path>
                  {/each}
                </g>
              {/if}
            </g>
          </g>
        </svg>
    {/snippet}

    {#if hasText && !textSet.usesCustomFlow && shouldUseNativeTextPreview && nativePreviewData}
      <img class="native-text-preview" style={nativePreviewStyle} src={nativePreviewData} alt="" />
    {/if}

    <!-- A piece of words with a text effect on it; a reel's letter is a window on its column. -->
    {#snippet wordPiece(piece)}{#if piece.column}<span style={REEL_WINDOW}><span style={piece.style}>{piece.column}</span></span>{:else}<span style={piece.style}>{piece.text}</span>{/if}{/snippet}
    {#if hasText && !textSet.usesCustomFlow && (!shouldUseNativeTextPreview || !nativePreviewData || showBlockTextVisual)}
      <div class="text-content" style={textStyle}>
        <!--
          Two elements, not three and not one. The placement and the face share `.text-span`,
          because an anchor around them bought nothing and cost the placement: an inline-block is
          baseline-aligned inside its parent's line box, which pushed short text down (see
          textAnchorStyle). The mirror, the small-caps and the text-shadow stay on their own
          `.text-glyphs` inside it, because `transform` cannot be written twice on one element —
          the mirror would replace the rotation and the fit-scale rather than compose with them.

          A LINE IS FOLDED IN when there is only one of it, which is most captions. The per-line
          styles are alignment and spacing, and on a single line they say the same thing one level
          up — 225 labels on the GAIA panel is 225 elements saved.
        -->
        {#if ghostPieces}
          <!-- The words a swap replaced, leaving with their "out" effect (see Text effects above). -->
          {#key ghostText.seq}
            <span class="text-span text-ghost" aria-hidden="true" style="{ghostText.anchor}; {ghostText.span}">
              <span class="text-glyphs" style={ghostText.glyph}>
                {#each ghostPieces as linePieces, index}
                  <span class="text-line ghost-line" style={ghostText.lineStyles?.[index] ?? ''}>{#each linePieces as piece}{@render wordPiece(piece)}{/each}</span>
                {/each}
              </span>
            </span>
          {/key}
        {/if}
        <span class="text-span ce-colour-anim" style="{textAnchorStyle}; {textSpanStyle}{labelLive && labelMotion.marker ? '; isolation:isolate' : ''}">
          <span
            bind:this={textGlyphElement}
            class="text-glyphs"
            class:hidden-glyphs={(shouldUseNativeTextPreview && nativePreviewData) || showBlockTextVisual}
            style={textGlyphAndLineStyle}
          >
            {#if foldsSoleLine}
              {#if livePieces}
                {#each livePieces[0] as piece}{@render wordPiece(piece)}{/each}
              {:else}
                {blockLineDomText(svgTextLines[0])}
              {/if}
            {:else}
              {#each svgTextLines as line, index}
                <span class="text-line" style={blockLineDomStyleFor(index)}>{#if livePieces}{#each livePieces[index] as piece}{@render wordPiece(piece)}{/each}{:else}{blockLineDomText(line)}{/if}</span>
              {/each}
            {/if}
          </span>
          {#if labelLive}
            <LabelMotion
              motion={labelMotion}
              words={renderedTextContent}
              ownWords={String(text?.content ?? '')}
              fxLive={labelFx}
              demoAllowed={labelDemoAllowed}
              padLeft={contentBox.textPaddingLeft}
              padRight={contentBox.textPaddingRight}
              markerColour={labelSection?.markerColour ?? 'FFFFD54A'}
              bind:demoText={labelDemoText}
            />
          {/if}
        </span>
      </div>
    {/if}

    {#if hasText && showCustomFlowLineDecorations}
      {@render customFlowLineDecorations('back')}
    {/if}

    <!--
      The text effect stack: shape/outline masks, outline, second stroke, shadow and glow
      copies, bevel, inner glow, inner shadow, reflection and fill. Both layout modes stack
      the same layers with the same attributes and offsets; only the primitive that puts
      glyphs on screen differs, so each mode passes its own drawing snippet in. `ns`
      namespaces the <defs> ids so both can coexist in one document.
    -->
    {#snippet textVisual(ns, fillGate, drawText)}
        <svg class="text-visual-svg" viewBox={`0 0 ${displayW} ${displayH}`} width={displayW} height={displayH} aria-hidden="true" style={textVisualEffectStyle || undefined}>
          {#if customTextureFill}
            <defs>
              <filter id={`${textShapeMaskId(ns)}-texture-tint`} x="0" y="0" width="100%" height="100%" color-interpolation-filters="sRGB">
                <feFlood flood-color={cssColor(textFill?.textureTint ?? 'FFFFFFFF')} result="tint" />
                <feBlend in="tint" in2="SourceGraphic" mode="multiply" />
              </filter>
              <pattern id={`${textShapeMaskId(ns)}-texture`} patternUnits="userSpaceOnUse"
                x={(displayW - customTextureSize) / 2 + numberOr(textFill?.textureOffsetX, 0)}
                y={(displayH - customTextureSize) / 2 + numberOr(textFill?.textureOffsetY, 0)}
                width={customTextureSize} height={customTextureSize}>
                <image href={textFillTextureUrl} width={customTextureSize} height={customTextureSize}
                  preserveAspectRatio="none" filter={`url(#${textShapeMaskId(ns)}-texture-tint)`} />
              </pattern>
            </defs>
          {/if}
          {#if textFx.innerGlowEnabled || textFx.innerShadowEnabled || textFx.bevelNeedsMask || textFx.outlineEnabled || textFx.stroke2Enabled || fillGate || textReflectionFadeEnabled}
            <defs>
              {#if textReflectionFadeEnabled}
                <linearGradient
                  id={textReflectionFadeGradientId(ns)}
                  gradientUnits="userSpaceOnUse"
                  x1={textReflectionFadeSpec.x1}
                  y1={textReflectionFadeSpec.y1}
                  x2={textReflectionFadeSpec.x2}
                  y2={textReflectionFadeSpec.y2}
                >
                  {#each textReflectionFadeSpec.stops as stop}
                    <stop offset={stop.offset} stop-color={stop.colour}></stop>
                  {/each}
                </linearGradient>
                <mask
                  id={textReflectionFadeMaskId(ns)}
                  maskUnits="userSpaceOnUse"
                  maskContentUnits="userSpaceOnUse"
                  x="0"
                  y="0"
                  width={displayW}
                  height={displayH}
                >
                  <rect x="0" y="0" width={displayW} height={displayH} fill={`url(#${textReflectionFadeGradientId(ns)})`}></rect>
                </mask>
              {/if}
              {#if textFx.innerGlowEnabled || textFx.innerShadowEnabled || textFx.bevelNeedsMask || textFx.stroke2Enabled || fillGate}
                <mask id={textShapeMaskId(ns)} maskUnits="userSpaceOnUse" x="0" y="0" width={displayW} height={displayH}>
                  <rect x="0" y="0" width={displayW} height={displayH} fill="#000"></rect>
                    {@render drawText({ 'fill': "#fff" }, 'mask', 0, 0, '', undefined)}
                </mask>
              {/if}
              {#if textFx.outlineEnabled && !textFx.outlineUseStroke}
                <mask id={textOutlineMaskId(ns)} maskUnits="userSpaceOnUse" x="0" y="0" width={displayW} height={displayH}>
                  <rect x="0" y="0" width={displayW} height={displayH} fill="#000"></rect>
                    {@render drawText({ 'fill': "#fff", 'stroke': "#fff", 'stroke-width': textFx.outlineOuterRadius * 2, 'stroke-linejoin': textFx.outlineJoin, 'paint-order': "stroke fill" }, 'mask', 0, 0, '', undefined)}
                    {@render drawText({ 'fill': "#000", 'stroke': "#000", 'stroke-width': textFx.outlineInnerRadius * 2, 'stroke-linejoin': textFx.outlineJoin, 'paint-order': "stroke fill" }, 'mask', 0, 0, '', undefined)}
                </mask>
              {/if}
            </defs>
          {/if}
          {#each textFx.visualLayers as layer}
            {#if layer.key === 'reflection'}
              <g opacity={textFx.reflectionIntensity} mask={textReflectionFadeEnabled ? `url(#${textReflectionFadeMaskId(ns)})` : undefined}>
                <g transform={reflectionMatrixTransform(textAxisCenter.x, textAxisCenter.y, textFx.reflectionAngle, textFx.reflectionDistance)}>
                    {@render drawText({ 'fill': textFx.reflectionColour }, 'reflection', 0, 0, '', undefined)}
                </g>
              </g>
            {:else if layer.key === 'softShadow'}
                {@render drawText({ 'fill': textFx.shadowColour }, 'softShadow', + numberOr(textEffects?.shadowOffsetX, 1), + numberOr(textEffects?.shadowOffsetY, 1), '', undefined)}
            {:else if layer.key === 'longShadow'}
                {#each textFx.longShadowCopies as shadowCopy}
                  <g opacity={shadowCopy.opacity}>
                    {@render drawText({ 'fill': textFx.shadowColour }, 'mask', + shadowCopy.dx, + shadowCopy.dy, '', undefined)}
                  </g>
                {/each}
            {:else if layer.key === 'glow'}
                {#each textFx.glowLayers as glowLayer}
                  {@render drawText({ 'fill': glowLayer.colour }, 'mask', 0, 0, `${glowLayer.blur > 0 ? `;filter:blur(${glowLayer.blur}px)` : ''}`, undefined)}
                {/each}
            {:else if layer.key === 'motion'}
                {#each textFx.motionCopies as motionCopy}
                  <g opacity={motionCopy.opacity}>
                    {@render drawText({ 'fill': textFx.motionColour }, 'mask', + motionCopy.dx, + motionCopy.dy, '', undefined)}
                  </g>
                {/each}
            {:else if layer.key === 'bevelOuter'}
                <g>
                  {@render drawText({ 'fill': textFx.bevelHighlightColour, 'opacity': textFx.bevelHighlightOpacity }, 'mask', - textFx.bevelDepth, - textFx.bevelDepth, '', undefined)}
                  {@render drawText({ 'fill': textFx.bevelShadowColour, 'opacity': textFx.bevelShadowOpacity }, 'mask', + textFx.bevelDepth, + textFx.bevelDepth, '', undefined)}
                </g>
            {:else if layer.key === 'outline'}
              <g style={withFilter('', textFx.filterValue)}>
                {#if textFx.outlineUseStroke}
                    {@render drawText({ 'fill': "none", 'stroke': textFx.outlineColour, 'stroke-width': (textFx.outlinePlacement === 'center' ? Math.max(1, textFx.outlineThickness) : Math.max(1, textFx.outlineThickness * 2)), 'stroke-dasharray': textFx.outlineDashArray || undefined, 'stroke-linejoin': textFx.outlineJoin }, 'text', 0, 0, '', textFx.outlinePlacement === 'inner' ? `url(#${textShapeMaskId(ns)})` : undefined)}
                {:else}
                  <rect x="0" y="0" width={displayW} height={displayH} fill={textFx.outlineColour} mask={`url(#${textOutlineMaskId(ns)})`}></rect>
                {/if}
              </g>
            {:else if layer.key === 'stroke2'}
              <g style={withFilter('', textFx.filterValue)}>
                  {@render drawText({ 'fill': "none", 'stroke': textFx.stroke2Colour, 'stroke-width': (textFx.stroke2Placement === 'center' ? Math.max(1, numberOr(textEffects?.stroke2Thickness, 1)) : Math.max(1, numberOr(textEffects?.stroke2Thickness, 1) * 2)), 'stroke-dasharray': textFx.stroke2DashArray || undefined, 'stroke-linejoin': "round" }, 'text', 0, 0, '', textFx.stroke2Placement === 'inner' ? `url(#${textShapeMaskId(ns)})` : undefined)}
              </g>
            {:else if layer.key === 'fill'}
              <g style={withFilter('', textFx.filterValue)}>
                {#if customTextureFill && !textFx.knockout}
                  <g opacity={customTextureOpacity}>
                    {@render drawText({ 'fill': `url(#${textShapeMaskId(ns)}-texture)` }, 'text', 0, 0, '', undefined)}
                  </g>
                {:else if fillGate && !textFx.knockout}
                  <foreignObject x="0" y="0" width={displayW} height={displayH} mask={`url(#${textShapeMaskId(ns)})`} style="pointer-events:none;">
                    <div xmlns="http://www.w3.org/1999/xhtml" style={`${textFillLayerStyle};pointer-events:none;`}></div>
                  </foreignObject>
                {:else if !textFx.knockout}
                    {@render drawText({ 'fill': textFx.mainFillColour }, 'text', 0, 0, '', undefined)}
                {/if}
              </g>
            {:else if layer.key === 'innerShadow'}
                {@render drawText({ 'fill': textFx.innerShadowColour }, 'mask', + numberOr(textEffects?.innerShadowOffsetX, 1), + numberOr(textEffects?.innerShadowOffsetY, 1), `;${textFx.innerShadowBlurValue ? `filter:${textFx.innerShadowBlurValue};` : ''}`, `url(#${textShapeMaskId(ns)})`)}
            {:else if layer.key === 'bevelInner'}
                {@render drawText({ 'fill': textFx.bevelHighlightColour, 'opacity': textFx.bevelHighlightOpacity }, 'mask', - textFx.bevelDepth, - textFx.bevelDepth, '', `url(#${textShapeMaskId(ns)})`)}
                {@render drawText({ 'fill': textFx.bevelShadowColour, 'opacity': textFx.bevelShadowOpacity }, 'mask', + textFx.bevelDepth, + textFx.bevelDepth, '', `url(#${textShapeMaskId(ns)})`)}
            {:else if layer.key === 'innerGlow'}
                  {@render drawText({ 'fill': textFx.innerGlowColour }, 'innerGlow', 0, 0, '', `url(#${textShapeMaskId(ns)})`)}
            {/if}
          {/each}
        </svg>
    {/snippet}

    <!-- Custom flow: one <text> per glyph, placed and rotated along the path. -->
    {#snippet glyphTextRun(attrs, styleKey, dx, dy, styleSuffix, groupMask)}
      <g transform={textSvgMirrorTransform} mask={groupMask}>
        {#each customTextLayout.glyphs as glyph}
          {#if glyph.render}
            <text
              x={customTextOrigin.x + glyph.x + dx}
              y={customTextOrigin.y + glyph.y + dy}
              text-anchor="middle"
              dominant-baseline="middle"
              {...attrs}
              style={`${svgTextStyleFor(styleKey)}${styleSuffix}`}
              transform={glyph.rotation ? `rotate(${glyph.rotation} ${customTextOrigin.x + glyph.x + dx} ${customTextOrigin.y + glyph.y + dy})` : null}
            >{glyph.char}</text>
          {/if}
        {/each}
      </g>
    {/snippet}

    <!-- Block layout: one <text> per line on the shared baseline grid. -->
    {#snippet lineTextRun(attrs, styleKey, dx, dy, styleSuffix, groupMask)}
      <g transform={textSvgBlockTransform}>
        <g transform={textSvgMirrorTransform} mask={groupMask}>
          {#each svgTextLines as line, index}
            <text
              x={blockSvgLineXFor(index) + dx}
              y={svgTextBaseY + (index * svgTextLineHeight) + dy}
              text-anchor={blockSvgLineAnchorFor(index)}
              dominant-baseline={svgBlockTextDominantBaseline}
              {...attrs}
              style={blockSvgLineStyleFor(index, `${svgTextStyleFor(styleKey)}${styleSuffix}`)}
            >{line}</text>
          {/each}
        </g>
      </g>
    {/snippet}

    {#if hasText && textSet.usesCustomFlow}
      <!-- No foreignObject fill here: WebView2 intermittently drops masked foreignObject fills for
           custom-flow SVG text, so its glyphs are filled directly and labels still render. -->
      {@render textVisual('custom', false, glyphTextRun)}
    {/if}

    {#if hasText && showBlockTextVisual}
      {@render textVisual('block', needsVisualTextFill, lineTextRun)}
    {/if}

    {#if hasText && showBlockLineDecorations}
      {@render blockLineDecorations('front')}
    {/if}

    {#if frontPatterns}
      <!-- Patterns in front of the content: over the text, clipped to the control's shape. -->
      <PatternLayers {background} place="front" width={displayW} height={displayH} clip={frontPatternClip} reducedMotion={patternsStill} animations={activeKeyframes?.patterns ?? null} timing={activeTransitions?.rootTransitions?.get?.('colour') ?? null} />
    {/if}
  </div>
  </EffectSurface>

  {#if keyWords.length}
    <div class="key-words" aria-hidden="true">
      {#each keyWords as word (word.id)}
        <div class="key-word" data-emitted-word style={word.style}>{word.text}</div>
      {/each}
    </div>
  {/if}

  {#if showCustomHitZones && customHitZoneEntries.length}
    <div class="custom-hit-zone-label-tray" aria-hidden="true">
      {#each customHitZoneEntries as [zoneName] (zoneName)}
        <span>{zoneName}</span>
      {/each}
    </div>
  {/if}

  {#if childControls.length}
    <!-- Nested children: DOM nesting makes their Transform.x/y parent-relative
         for free. The clip/origin layers carry no pointer events; children
         re-enable their own.

         Parent-relative is also why each child is handed its own COORDINATE FRAME here —
         `frameControls` (its siblings) and `frameSize` (this container's content box). Everything
         a child snaps to, measures against or multi-drags with lives in that frame. `allControls`
         still goes down unchanged and still means the panel's top-level list: the LCD and pixel
         displays resolve a data source out of it by name, which is a lookup, not geometry. -->
    <div class="children-clip" class:clipped={childrenClip} class:children-interactive={mouseChildrenTakePointer}
      style={`${childrenClip && childrenClipRadius ? `border-radius:${childrenClipRadius}px;` : ''}${scrollViewport ? `width:${scrollViewport.w}px;height:${scrollViewport.h}px;` : ''}${tabPageRect ? `left:${tabPageRect.x}px;top:${tabPageRect.y}px;width:${tabPageRect.w}px;height:${tabPageRect.h}px;` : ''}${scrollLive && scrollFade ? `-webkit-mask-image:${scrollFade};mask-image:${scrollFade};` : ''}`}>
      <div class="children-origin" class:scope-open={childScopeOpen} style="left:{childrenPad.left - childScroll.x - (tabPageRect?.x ?? 0)}px; top:{childrenPad.top - childScroll.y - (tabPageRect?.y ?? 0)}px;">
        {#if childFold}
          <SceneryGround
            annotate={!editorInteractionEnabled}
            controls={childFold.ground}
            {allControls}
            {panelControls}
            panelWidth={childFrameSize.width}
            panelHeight={childFrameSize.height}
            {scale}
            hiddenIds={childHold?.heldIds ?? new Set()}
          />
        {/if}
        {#each childLiveControls as child (child._children?.Core?.id)}
          <CanvasControlNested
            control={child}
            {scale}
            {editorInteractionEnabled}
            {snapToGrid}
            {gridSize}
            {gridOriginX}
            {gridOriginY}
            {panelLocked}
            {allControls}
            frameControls={childControls}
            frameSize={childFrameSize}
            {panelWidth}
            {panelHeight}
            {onDragStart}
            {onDragEnd}
            {panelControls}
            {childPreviewPropsFor}
            parentOffset={childParentOffset}
            parentChainIds={childParentChainIds}
            parentGrid={myGridSection}
            layoutPosition={childPositions?.get(child._children?.Core?.id) ?? null}
            {...(childPreviewPropsFor?.(child) ?? {})}
          />
        {/each}
      </div>
    </div>
  {/if}

  {#if tabLive}
    <TabMotion
      motion={tabMotion}
      control={renderControl}
      width={displayW}
      height={displayH}
      pages={tabPages(renderControl)}
      realIndex={activePageIndex(renderControlBase)}
      drawnIndex={activePageIndex(renderControl)}
      fxLive={!$systemReducedMotion}
      demoAllowed={tabSection?.__testSignals !== false}
      accent={cssColor(renderControl?._children?.TabContainer?.accentColour ?? 'FFE2A52C')}
      ink={cssColor(renderControl?._children?.TabContainer?.activeLabelColour ?? 'FFFFFFFF')}
      chip={cssColor(renderControl?._children?.TabContainer?.activeTabColour ?? 'FF3A5A80')}
      bind:demoIndex={tabDemoIndex}
    />
  {/if}
  {#if menuBarLive}
    <MenuBarMotion
      motion={menuBarMotion}
      width={displayW}
      height={displayH}
      open={previewMenuBar?.open ?? ''}
      lit={previewMenuBar?.lit ?? ''}
      titleIds={menuBarTitleIds}
      fxLive={!$systemReducedMotion}
      demoAllowed={menuBarSection?.__testSignals !== false}
      accent={cssColor(menuBarSection?.accent || menuBarSection?.litColour || 'FF3A5A80')}
      bind:demoLit={menuBarDemoLit}
    />
  {/if}
  {#if scrollLive}
    <ScrollMotion
      motion={scrollMotion}
      control={renderControl}
      width={displayW}
      height={displayH}
      real={childScrollReal}
      fxLive={!$systemReducedMotion}
      demoAllowed={scrollSection?.__testSignals !== false}
      accent={cssColor(renderControl?._children?.ScrollArea?.accentColour ?? 'FF5B9BD5')}
      ink={cssColor(textFill?.colour ?? 'FFFFFFFF')}
      bind:drawnOffset={scrollDrawn}
      bind:fade={scrollFade}
    />
  {/if}
  {#if frameLive}
    <FrameMotion
      motion={frameMotion}
      width={displayW}
      height={displayH}
      radius={childrenClipRadius}
      fxLive={!$systemReducedMotion}
      demoAllowed={frameSection?.__testSignals !== false}
      accent={cssColor(renderControl?._children?.Frame?.accentColour ?? 'FF5B9BD5')}
    />
  {/if}

  {#if inlineTextEditing}
    <!-- svelte-ignore a11y_autofocus -->
    <textarea
      class="inline-text-editor"
      bind:value={inlineTextValue}
      autofocus
      onfocus={(e) => e.target.select()}
      onblur={commitInlineTextEdit}
      onkeydown={handleInlineTextKey}
      onmousedown={(e) => e.stopPropagation()}
      ondblclick={(e) => e.stopPropagation()}
    ></textarea>
  {/if}

  <CanvasControlSelectionOverlay
    showHandles={editorInteractionEnabled && isSelected && !isEditorLocked && $selectedComponentIds.size <= 1 && !inlineTextEditing}
    {handles}
    {handleStyle}
    onResizeStart={handleResizeStart}
    onRotateStart={handleRotateStart}
    showMeasurements={isDragging || isResizing}
    {snapGuides}
    {distanceLabels}
    {isKeyObject}
    angleLabel={isRotating && transientRotation != null ? `${normalizeRotation(transientRotation)}°` : null}
    overlayOffsetX={displayX + parentOffset.x}
    overlayOffsetY={displayY + parentOffset.y}
  />
</div>

<style>
  .canvas-control {
    position: absolute;
    box-sizing: border-box;
    cursor: default;
  }
  /* `isolation` makes a control a stacking context of its own, still in the document-order band (no
     z-index: SceneryGround says why there is none). Without it the layers inside a control — its
     words at z-index 2, a part's frames — join the SURFACE's stacking and paint over every later
     control drawn above them: a Label's words showed through the panel laid over it, and the Film
     Festival's Inception cut to black and kept its title. A control's own blend mode sits on this
     element, so it still blends with what is behind it. Not for a control with a layer inside that
     blends (blendsThroughControl): that layer has to reach what is behind the control, and in a
     context of its own it would blend with nothing — a Photoshop knob's dodge layers went white. */
  .canvas-control.stacks-alone {
    isolation: isolate;
  }
  .canvas-control.embedded { pointer-events: none; }
  .macro-knob-ring { position: absolute; border-radius: 50%; pointer-events: none; }

  /* THE DRAG AFFORDANCE. The canvas had exactly two cursors — the resize handles' arrows and this
     `default` — so nothing on the surface ever said a control could be dragged; you found out by
     trying it. `move` rather than `grab`: the gesture is a direct positional move, and the eight
     handles ringing a selected control are already pointing at the resize story.

     It reflects state on both sides. Locked is excluded by the class condition rather than by a
     later override, so there is no moment where a not-allowed control claims to be draggable; and
     `dragging` waits for dragEngaged, not for the mousedown, because the first four screen pixels
     of a press are still a click and swapping the cursor there makes an ordinary selection twitch. */
  .canvas-control.editor-draggable {
    cursor: move;
  }

  .canvas-control.editor-draggable.dragging {
    cursor: grabbing;
  }

  /* --- Mouse section, preview/runtime only (see mouseAppliesToSurface) --- */

  /* interceptClicks off: the pointer passes straight through to whatever sits
     behind. A container whose Child Clicks remains on still hands nested
     controls their own pointer events back, so a decorative frame can stop
     taking clicks without disabling the controls it contains. */
  .canvas-control.mouse-transparent {
    pointer-events: none;
  }

  /* interceptChildClicks on: nested controls become targets in their
     own right, rather than the control being one opaque hit area.
     Qualified by .preview-interactive, like every other re-enable in this
     file: outside preview a click on a child must still select the container,
     which is how a group gets dragged as a unit. */
  .canvas-control.preview-interactive .children-clip.children-interactive {
    pointer-events: auto;
  }

  /* focusOutline on: a visible ring when focus arrives by keyboard. Pointer
     focus stays unmarked — :focus-visible, not :focus — which is the behavior
     a plugin UI wants. */
  .canvas-control.mouse-focus-outline:focus-visible {
    outline: 2px solid #5B9BD5;
    outline-offset: 1px;
  }


  /* Nested-children layers. Transparent to pointer events so Child Clicks off
     makes the container one hit target; the on-state below re-enables both the
     layer and each nested control. */
  .children-clip {
    position: absolute;
    inset: 0;
    pointer-events: none;
  }
  .children-clip.clipped {
    overflow: hidden;
    /* Rounded with the container it is clipping to. `overflow: hidden` on its own clips to the
       BORDER BOX, which is square — so a child overhanging a rounded corner stayed visible in the
       little triangle outside the curve, while the scenery compiler's <clipPath> (which rebuilds
       the same radius) cut it away. The two disagreed on exactly the pixels a corner radius is
       for, and a scenery layer locking made the difference appear. The radius is set inline
       alongside this, from the container's own Corners. */
  }
  .children-origin {
    position: absolute;
    width: 100%;
    height: 100%;
    pointer-events: none;
  }
  /* Child Clicks is true by default on the four container types to preserve the behaviour panels
     had before they exposed a Mouse section. Turning it off now has the documented far-end effect:
     the child stays drawn, but the pointer targets the container. Scoped to preview-interactive on
     purpose; editor selection keeps using the separate selected-child rule below. */
  .children-clip.children-interactive .children-origin :global(.canvas-control.preview-interactive) {
    pointer-events: auto;
  }

  /* A SELECTED child is directly interactive in the editor too: double-click
     drills into a container (selecting the child under the pointer), and from
     then on the child can be dragged/resized itself. Deselect (Esc steps back
     out to the parent) and the container is one draggable unit again. */
  .children-origin :global(.canvas-control.selected) {
    pointer-events: auto;
  }

  /* ...and so are its SIBLINGS, once something inside this container is selected (see
     stores/selectionScope.js). Direct children only: a sibling that is itself a container takes the
     click as a whole, one double-click from its own contents, as the Figma model has it. */
  .children-origin.scope-open > :global(.canvas-control) {
    pointer-events: auto;
  }

  /* In-place text editor (double-click a text-bearing control). Sized by the
     control, screen-legible at every zoom via --inv-scale. */
  .inline-text-editor {
    position: absolute;
    inset: 0;
    width: 100%;
    height: 100%;
    box-sizing: border-box;
    background: rgba(12, 20, 28, 0.85);
    border: calc(1px * var(--inv-scale, 1)) solid #5B9BD5;
    border-radius: 2px;
    color: #FFF;
    font-family: inherit;
    font-size: calc(12px * var(--inv-scale, 1));
    text-align: center;
    padding: calc(2px * var(--inv-scale, 1));
    resize: none;
    outline: none;
    overflow: hidden;
    z-index: 20;
    pointer-events: auto;
  }

  /* Container highlighted as the live drop target during a canvas drag. */
  .canvas-control.drop-target {
    outline: calc(2px * var(--inv-scale, 1)) dashed #5B9BD5;
    outline-offset: calc(1px * var(--inv-scale, 1));
    background: rgba(91, 155, 213, 0.10);
  }

  /* TextInput editable field: fills the control, styled via inline tiStyle. */
  .canvas-text-input {
    position: absolute;
    inset: 0;
    width: 100%;
    height: 100%;
    box-sizing: border-box;
    background: transparent;
    border: none;
    outline: none;
    margin: 0;
  }
  .canvas-text-input:read-only {
    cursor: default;
  }

  /* Listbox filter-box input, pinned to the top of the control. */
  .canvas-listbox-filter {
    position: absolute;
    top: 2px; left: 4px; right: 4px;
    box-sizing: border-box;
    background: rgba(0, 0, 0, 0.3);
    border: 1px solid rgba(255, 255, 255, 0.18);
    border-radius: 4px;
    color: inherit;
    font: inherit;
    padding: 0 6px;
    outline: none;
    z-index: 4;
  }
  /* .control-content is click-through so the wrapper owns editor selection.
     In preview these native fields must take the pointer themselves. */
  .canvas-control.preview-interactive .canvas-listbox-filter,
  .canvas-control.preview-interactive .canvas-text-input {
    pointer-events: auto;
  }
  .canvas-listbox-filter:focus-visible { border-color: #5B9BD5; }

  .control-content {
    position: absolute;
    inset: 0;
    overflow: hidden;
    pointer-events: none;
  }
  /* A knob's or slider's readout and thrown words hang past its box (SliderFamilyRenderer clips its
     drawing to the box itself instead); so do a Text input's focus ring and floated name
     (TextInputMotion.svelte). */
  .control-content.labels-hang { overflow: visible; }

  /* Words a button threw: up from the key by --ce-emit-y, growing a little, and fading after they
     have been read (the slider renderer's thrown words, on a key). From/to only: a percentage stop
     in a component's keyframes puts its class on every element it draws (Svelte 5). */
  .key-words { position: absolute; inset: 0; overflow: visible; pointer-events: none; }
  .key-word {
    position: absolute;
    transform: translate(-50%, -50%);
    white-space: nowrap;
    line-height: 1;
    font-weight: 700;
    text-shadow: 0 1px 0 rgba(0, 0, 0, 0.25);
    animation-name: ce-key-word-move, ce-key-word-fade;
    animation-fill-mode: both;
  }
  @keyframes ce-key-word-move {
    from { translate: 0 0; scale: 0.85; }
    to { translate: 0 var(--ce-emit-y, -36px); scale: 1.12; }
  }
  @keyframes ce-key-word-fade {
    from { opacity: 1; }
    to { opacity: 0; }
  }

  /* A plain fill paints on .control-content and text on .text-span; both glide with the control's
     colour timing, which arrives as an inherited custom property (utils/transitionCss.js). */
  .control-content,
  .ce-colour-anim {
    transition: var(--ce-colour-transition, none);
  }
  /* Keyframe colour frames (utils/keyframeAnimation.js, HOW COLOUR DRAWS). The variables inherit,
     and a container draws the controls inside it inside its own element, so every control starts
     from none; a control with colour frames sets its own inline, which wins. Then the fill where
     it is absorbed onto this element, and the control's text. */
  .canvas-control { --ce-kf-paint: none; --ce-kf-shape: none; --ce-kf-stroke: none; --ce-kf-text: none; --ce-kf-gradient: none; }
  .control-content.absorbs-fill { animation: var(--ce-kf-paint, none); }
  /* An Image with motion: ImageMotion draws the picture, so the box draws only its colour under it. */
  .control-content.img-own { background-image: none !important; }
  /* An absorbed gradient plays its turn and shift frames instead (utils/gradientPaint.js). */
  .control-content.absorbs-fill.absorbs-gradient { animation: var(--ce-kf-gradient, none); }
  .text-span { animation: var(--ce-kf-text, none); }
  .control-background { position: absolute; inset: 0; overflow: visible; pointer-events: none; }

  .interaction-debug-badge {
    position: absolute;
    top: 4px;
    left: 4px;
    max-width: calc(100% - 8px);
    padding: 3px 7px;
    border-radius: 999px;
    background: rgba(18, 18, 18, 0.9);
    border: 1px solid rgba(91, 155, 213, 0.45);
    color: #D7ECFF;
    font-size: 9px;
    line-height: 1;
    white-space: nowrap;
    overflow: hidden;
    text-overflow: ellipsis;
    pointer-events: none;
    z-index: 12;
  }

  .custom-hit-zone-overlay {
    position: absolute;
    inset: 0;
    pointer-events: none;
    z-index: 30;
    overflow: visible;
  }

  .custom-hit-zone {
    position: absolute;
    box-sizing: border-box;
    border: 1px dashed rgba(245, 184, 61, 0.9);
    background: rgba(245, 184, 61, 0.08);
    color: #FFE2A1;
    font-size: 9px;
    line-height: 1;
    overflow: visible;
  }

  .custom-hit-zone.ring-zone {
    border-style: solid;
    box-shadow: inset 0 0 0 4px rgba(245, 184, 61, 0.12);
  }

  .custom-hit-zone-label-tray {
    position: absolute;
    left: 0;
    top: -32px;
    z-index: 46;
    display: flex;
    align-items: center;
    gap: 4px;
    max-width: max(220px, 100%);
    overflow: hidden;
    white-space: nowrap;
    background: rgba(20, 18, 12, 0.94);
    border: 1px solid rgba(245, 184, 61, 0.38);
    border-radius: 4px;
    box-shadow: 0 6px 16px rgba(0, 0, 0, 0.38);
    opacity: 0;
    padding: 4px 6px;
    pointer-events: none;
    transform: translateY(3px);
    transition:
      opacity 90ms ease,
      transform 90ms ease;
  }

  .canvas-control:hover > .custom-hit-zone-label-tray,
  .canvas-control.selected > .custom-hit-zone-label-tray,
  .canvas-control:focus-within > .custom-hit-zone-label-tray {
    opacity: 1;
    transform: translateY(0);
  }

  .custom-hit-zone-label-tray span {
    min-width: 0;
    max-width: 120px;
    overflow: hidden;
    padding: 2px 6px;
    border-radius: 3px;
    background: rgba(245, 184, 61, 0.12);
    color: #FFE2A1;
    font-size: 9px;
    font-weight: 800;
    line-height: 1.1;
    text-overflow: ellipsis;
  }

  .text-content {
    position: absolute;
    inset: 0;
    box-sizing: border-box;
    overflow: hidden;
    line-height: 1;
  }

  .combobox-arrow {
    position: absolute;
    right: 10px;
    top: 50%;
    width: 0;
    height: 0;
    border-left: 4px solid transparent;
    border-right: 4px solid transparent;
    border-top: 5px solid rgba(255, 255, 255, 0.78);
    transform: translateY(-35%);
    pointer-events: none;
    z-index: 14;
  }
  /* The Combobox's Arrow turn (utils/comboboxMotion.js): over while the list is open. */
  .combobox-arrow.cb-turned { transform: translateY(-65%) rotate(180deg); }
  .combobox-arrow.cb-turns { transition: transform 220ms cubic-bezier(0.2, 0.8, 0.3, 1); }

  .icon-content {
    position: absolute;
    box-sizing: border-box;
    pointer-events: none;
  }

  .lamp-indicator {
    position: absolute;
    box-sizing: border-box;
    pointer-events: none;
    z-index: 1;
    transition: background 120ms ease-out, box-shadow 120ms ease-out;
  }

  .lamp-bat {
    display: block;
    overflow: visible;
  }

  .icon-image {
    display: block;
  }

  /*
   * Was two elements: `.text-anchor` positioned the block, `.text-span` was the inline-block the
   * glyphs and their transforms lived in. `display:inline-block` is kept because `transform` and
   * `transform-origin: center center` in textSpanStyle are relative to this box — but note that
   * `position:absolute` blockifies it, which is the point: an inline-block is baseline-aligned
   * inside its parent's line box, and that is what used to push short text down. Absolute
   * positioning removes the line box, so the element lands exactly where left/top put it.
   *
   * `max-width` is no longer set here; it comes in through textAnchorStyle as a pixel value, which
   * would beat any percentage written at this level anyway.
   */
  .text-span {
    position: absolute;
    display: inline-block;
    min-width: 0;
    white-space: pre-wrap;
    word-break: break-word;
  }

  /*
   * The glyph box, and — when there is only one line — that line as well. `display:block` either
   * way: the folded line needs it, and blockLinePaintStyles deliberately leaves it out so that a
   * line folded onto an inline-block would not blockify it.
   */
  .text-glyphs {
    display: block;
  }

  .text-line {
    display: block;
    min-width: 0;
  }

  /* A swap's outgoing words: on top of nothing and under the live text, never in the way. */
  .text-ghost {
    pointer-events: none;
  }

  .ghost-line {
    white-space: pre;
  }

  .text-glyphs.hidden-glyphs {
    color: transparent !important;
    -webkit-text-fill-color: transparent;
    -webkit-text-stroke-width: 0 !important;
    -webkit-text-stroke-color: transparent !important;
    text-shadow: none !important;
    filter: none !important;
  }

  .text-decoration-svg,
  .text-visual-svg {
    position: absolute;
    inset: 0;
    width: 100%;
    height: 100%;
    display: block;
    pointer-events: none;
  }

  .native-text-preview {
    position: absolute;
    inset: 0;
    width: 100%;
    height: 100%;
    object-fit: fill;
    pointer-events: none;
  }

  /* Selection/hover/drop outlines are screen-space UI drawn inside the scaled
     surface — widths ride --inv-scale so they read the same at every zoom. */
  .canvas-control:hover:not(.locked) {
    outline: calc(1px * var(--inv-scale, 1)) solid rgba(91, 155, 213, 0.4);
  }

  .canvas-control.preview-surface:hover:not(.locked) {
    outline: none;
  }

  .canvas-control.preview-interactive {
    cursor: default;
    outline: none;
    touch-action: none;
    overscroll-behavior: contain;
    user-select: none;
    -webkit-user-select: none;
  }

  .canvas-control.preview-interactive[data-preview-role='button'],
  .canvas-control.preview-interactive[data-preview-role='checkbox'],
  .canvas-control.preview-interactive[data-preview-role='radio'],
  .canvas-control.preview-interactive[data-preview-role='combobox'] {
    cursor: pointer;
  }

  .canvas-control.preview-interactive[data-preview-role='slider'],
  .canvas-control.preview-interactive[data-preview-role='spinbutton'] {
    cursor: ns-resize;
  }

  .canvas-control.preview-disabled {
    cursor: not-allowed;
  }

  .canvas-control.preview-keyboard-focus::after,
  .canvas-control.preview-highlighted::before {
    content: '';
    position: absolute;
    inset: -6px;
    border-radius: 12px;
    pointer-events: none;
  }

  .canvas-control.preview-keyboard-focus::after {
    border: 1px solid rgba(91, 155, 213, 0.6);
  }

  /* A component carrying panel knobs: the keyboard ring goes round the knob that has the focus, as
     it went round that knob on the panel, not round the whole component. Same ring, same place. */
  .canvas-control.preview-keyboard-focus.carries-knobs::after {
    content: none;
  }

  .canvas-control.preview-keyboard-focus.carries-knobs :global(.interactive-part[data-focus-ring])::after {
    content: '';
    position: absolute;
    inset: -6px;
    border-radius: 12px;
    pointer-events: none;
    border: 1px solid rgba(91, 155, 213, 0.6);
  }

  .canvas-control.preview-highlighted::before {
    border: 1px dashed rgba(255, 196, 84, 0.7);
  }

  /* Tinted by the control's layer when that layer has a colour code, blue otherwise. The key-object
     rule below still wins, because "this is the one the others align to" is a stronger thing to say
     than "this is on the scenery layer". */
  .canvas-control.selected {
    outline: calc(2px * var(--inv-scale, 1)) solid var(--layer-tint, #5B9BD5);
    outline-offset: calc(-1px * var(--inv-scale, 1));
  }

  .canvas-control.selected.key-object {
    outline-color: #E5A029;
  }

  .canvas-control.hidden-component {
    opacity: 0.25 !important;
    outline: calc(1px * var(--inv-scale, 1)) dashed #666;
  }

  /* Hidden controls remain discoverable in the editor, but never paint or take
     focus in output preview (including a hidden container's descendants). */
  .canvas-control.hidden-component.preview-surface {
    display: none;
  }

  /* A HIDDEN CONTROL STOPS TAKING THE POINTER. `opacity: 0.25` alone left it fully interactive, so
     something you had deliberately made invisible still ate the click meant for what sits under it
     and still swallowed a marquee begun on top of it — the eye said "not there", the mouse said
     "very much there".

     pointer-events INHERITS. That is the trap already recorded on the .children-origin rules above
     (a blanket `none` once made every nested control unreachable in preview), and here it is the
     wanted behaviour rather than an accident: hiding a container dims its whole subtree, because
     the opacity applies to the subtree, and a child you cannot see must not be clickable either.
     Which means the deliberate re-enables — .preview-interactive, .selected and .scope-open — would punch
     straight back through it, and a selected child inside a hidden container would be the one
     clickable thing in an invisible group. `!important` on the descendant selector shuts both off
     inside a hidden subtree, and on the host selector too, so a hidden control that is itself a
     selected nested child does not re-enable itself.
     To work on a hidden control, unhide it. */
  .canvas-control.hidden-component,
  .canvas-control.hidden-component :global(.canvas-control) {
    pointer-events: none !important;
  }

  /* A LOCKED CONTROL IS CLICK-THROUGH. It used to intercept the press and then refuse to do
     anything with it (handleMouseDown returns early on isEditorLocked), which is the worst of both:
     the click is spent, whatever is underneath never sees it, and a marquee cannot even be started
     on top of a locked backdrop — the single most common thing to lock. Locked means "not a target",
     the way it does in every other design tool, and selecting one is the component tree's job.

     Scoped to the control's OWN lock, not `isEditorLocked`: when the whole PANEL is locked every
     control would go inert at once and the canvas would stop responding entirely, so panel-lock
     keeps the old swallow-and-refuse path (and the not-allowed cursor below, which is the only
     place that cursor can still be seen).

     Inheriting into the subtree is correct here too — locking a container locks what is inside it,
     which is already how buildDropCandidates treats one — and the same re-enables have to be
     shut off for the same reason as above. */
  .canvas-control.lock-click-through,
  .canvas-control.lock-click-through :global(.canvas-control) {
    pointer-events: none !important;
  }

  /* A custom component with no visible background renders transparent, so in
     edit mode it would be invisible until hovered/selected. This faint,
     edit-only dashed box + corner tag shows where it is. Suppressed once the
     control is selected (the selection outline takes over) and never present
     in preview/export (preview-surface). */
  .canvas-control.custom-component-hint:not(.selected):not(.preview-surface)::before {
    content: '';
    position: absolute;
    inset: 0;
    pointer-events: none;
    outline: 1px dashed rgba(120, 160, 210, 0.55);
    outline-offset: -1px;
    background: rgba(91, 155, 213, 0.04);
    z-index: 1;
  }

  .canvas-control.custom-component-hint:not(.selected):not(.preview-surface)::after {
    content: 'component';
    position: absolute;
    left: 0;
    top: 0;
    transform: translateY(-100%);
    pointer-events: none;
    padding: 0 4px;
    font-size: 8px;
    line-height: 1.5;
    letter-spacing: 0.03em;
    color: rgba(200, 220, 240, 0.75);
    background: rgba(30, 42, 56, 0.85);
    border-radius: 2px 2px 0 0;
    white-space: nowrap;
    z-index: 1;
  }

  /* Only reachable when the whole PANEL is locked: a control locked on its own is click-through
     (see .lock-click-through), so its cursor is whatever lies underneath, which is the honest
     answer for something that is not a target. */
  .canvas-control.locked {
    cursor: not-allowed;
  }

  .canvas-control.device-drop-compatible {
    outline: 2px solid rgba(124, 193, 141, 0.9);
    outline-offset: 2px;
    box-shadow: 0 0 0 4px rgba(124, 193, 141, 0.14);
  }

  .canvas-control.device-drop-warning {
    outline: 2px solid rgba(213, 180, 91, 0.95);
    outline-offset: 2px;
    box-shadow: 0 0 0 4px rgba(213, 180, 91, 0.16);
  }

  .canvas-control.device-drop-incompatible {
    outline: 2px solid rgba(213, 107, 107, 0.9);
    outline-offset: 2px;
    box-shadow: 0 0 0 4px rgba(213, 107, 107, 0.14);
  }

</style>
