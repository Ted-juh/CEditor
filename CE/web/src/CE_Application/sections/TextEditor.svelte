<script>
  import { onDestroy } from 'svelte';
  import Bold from 'lucide-svelte/icons/bold';
  import Italic from 'lucide-svelte/icons/italic';
  import Underline from 'lucide-svelte/icons/underline';
  import Strikethrough from 'lucide-svelte/icons/strikethrough';
  import Blend from 'lucide-svelte/icons/blend';
  import BrickWall from 'lucide-svelte/icons/brick-wall';
  import CaseSensitive from 'lucide-svelte/icons/case-sensitive';
  import Crosshair from 'lucide-svelte/icons/crosshair';
  import Droplet from 'lucide-svelte/icons/droplet';
  import ImageIcon from 'lucide-svelte/icons/image';
  import Minus from 'lucide-svelte/icons/minus';
  import Move from 'lucide-svelte/icons/move';
  import PaintBucket from 'lucide-svelte/icons/paint-bucket';
  import Palette from 'lucide-svelte/icons/palette';
  import Pencil from 'lucide-svelte/icons/pencil';
  import Sparkles from 'lucide-svelte/icons/sparkles';
  import Spline from 'lucide-svelte/icons/spline';
  import TextAlignJustify from 'lucide-svelte/icons/text-align-justify';
  import Type from 'lucide-svelte/icons/type';
  import { getSection, selectedControls, updateInspectorControlProperty as updateControlProperty, updateSelectedInspectorProperty as updateSelectedProperty } from '../stores/controls.js';
  import { effectiveSwatchColour } from '../utils/setSwatchValue.js';
  import { activePanel, selectedComponentIds } from '../stores/panels.js';
  import { attachedTo as attachedToOf, controlsById, LABEL_SHOWS, labelShows, labelSourceId } from '../utils/labelShows.js';
  import { authoredShownText } from '../utils/labelText.js';
  import { fontChoices, WEIGHT_OPTIONS, ensureStoredFontLoaded } from '../stores/appSettings.js';
  import { activateInspectorColorTarget } from '../stores/colorTarget.js';
  import { activeControlSet, controlSetSources } from '../stores/controlSets.js';
  import { resolveColourLiteral, tokenNameOf } from '../models/controlSets.js';
  import { ensureFillGradientSeeded, openFillGradientEditor } from '../stores/gradientTarget.js';
  import AlignmentPicker from '../properties/AlignmentPicker.svelte';
  import PropertyCell from '../properties/PropertyCell.svelte';
  import PropertyColor from '../properties/PropertyColor.svelte';
  import PropertySection from '../properties/PropertySection.svelte';
  import OpenInDock from '../properties/OpenInDock.svelte';
  import PropertyToggle from '../properties/PropertyToggle.svelte';
  import { stateEditScope } from '../stores/stateEditScope.js';
  import { sectionCollapse, setCollapsed } from '../stores/sectionCollapse.js';
  import { gradientToCSS } from '../utils/gradientCSS.js';
  import { deepClone } from '../utils/deepClone.js';
  import { browseImage, onImageBrowsed } from '../bridge/bridge.js';
  import NumberCell from '../properties/NumberCell.svelte';
  import TextDockEffects from '../components/typography/TextDockEffects.svelte';
  import { curvePresetsFor, curvePresetPatch } from '../utils/typographyModel.js';
  import { measuringContext } from '../utils/measuringContext.js';
  import TextLineDecorationControls from './TextLineDecorationControls.svelte';
  import {
    DEFAULT_TEXT_FILL_GRADIENT,
    FLOW_MODE_OPTIONS,
    TEXT_FILL_LAYER_ICONS,
    TEXT_FILL_LAYER_LABELS,
    TEXT_FILL_LAYER_ORDER,
    TEXT_CASE_OPTIONS,
    TEXT_POSITION_OPTIONS,
    TEXT_READING_OPTIONS,
    TEXT_SCRIPT_OPTIONS,
    TYPOGRAPHY_FEATURE_OPTIONS,
  } from './textEditorOptions.js';

  let {
    control = null,
    dock = false,
    dockGroup = $bindable('type'),
    dockLine = $bindable('underline'),
    dockEffect = $bindable('outline'),
    allowMultiSelection = true,
    textPathPrefix = 'Text',
    textOverride = null,
    editorScope = 'component-text',
  } = $props();

  const dockGroups = ['type', 'layout', 'fill', 'flow', 'lines', 'effects'];
  let multiEditing = $derived(allowMultiSelection && $selectedComponentIds.size > 1);

  function dockTabKeydown(event, index) {
    if (!['ArrowLeft', 'ArrowRight', 'Home', 'End'].includes(event.key)) return;
    event.preventDefault();
    const next = event.key === 'Home' ? 0 : event.key === 'End' ? dockGroups.length - 1
      : (index + (event.key === 'ArrowRight' ? 1 : -1) + dockGroups.length) % dockGroups.length;
    dockGroup = dockGroups[next];
    event.currentTarget.parentElement.children[next]?.focus();
  }

  let core = $derived(getSection(control, 'Core'));
  // A Label that shows something of a control, and the control it is attached to (utils/labelShows.js).
  let isPlainLabel = $derived(String(core?.controlType ?? '') === 'Label' && textPathPrefix === 'Text');
  let panelControls = $derived($activePanel?.controls ?? []);
  let panelIndex = $derived(controlsById(panelControls));
  let shownKind = $derived(isPlainLabel ? labelShows(control) : '');
  let shownSourceId = $derived(isPlainLabel ? labelSourceId(control) : '');
  let attachedId = $derived(isPlainLabel ? attachedToOf(control) : '');
  let attachedName = $derived(controlWords(panelIndex.get(attachedId)));
  let shownWords = $derived(shownKind ? (authoredShownText(control, panelControls) ?? '') : '');
  // Every other control on the panel, by name, for Shows and Attach to.
  let sourceChoices = $derived([...panelIndex.values()]
    .filter((entry) => String(entry?._children?.Core?.id ?? '') !== String(core?.id ?? ''))
    .map((entry) => ({ id: String(entry._children.Core.id), name: controlWords(entry) })));

  function controlWords(entry) {
    if (!entry) return '';
    const name = String(entry._children?.Core?.name ?? '').trim();
    const type = String(entry._children?.Core?.controlType ?? '');
    return name ? `${name} (${type})` : type;
  }

  function setShows(next) {
    set('Text.shows', next);
    // Showing something of no control yet: the one it is attached to, if any, needs no naming.
    if (next && !shownSourceId && sourceChoices[0] && !attachedId) set('Text.showsControl', sourceChoices[0].id);
  }

  function setShownSource(id) {
    set('Text.showsControl', id === attachedId ? '' : id);
  }

  function attachTo(id) {
    if (!id) return;
    set('Core.attachedTo', id);
    if (String(text?.showsControl ?? '') === id) set('Text.showsControl', '');
  }

  // Detached, it keeps showing what it showed: the control it was attached to, named.
  function detach() {
    if (shownKind && !String(text?.showsControl ?? '')) set('Text.showsControl', attachedId);
    set('Core.attachedTo', '');
  }
  let transform = $derived(getSection(control, 'Transform'));
  let text = $derived(textOverride ?? getSection(control, 'Text'));
  let textFill = $derived(text?._children?.Fill ?? null);
  let font = $derived(text?._children?.Font ?? null);
  let multiline = $derived(text?._children?.Multiline ?? null);
  let textEffects = $derived(text?._children?.Effects ?? null);
  let position = $derived(text?._children?.Position ?? null);
  let selectedFontOption = $derived(
    $fontChoices.find(option => option.value === (font?.family ?? 'Arial'))
    ?? $fontChoices.find(option => option.family === (font?.family ?? 'Arial'))
    ?? null
  );
  let weightedFontSelected = $derived(selectedFontOption?.supportsWeight === true);
  let effectiveWeightValue = $derived(font?.weightValue ?? (font?.weight === 'Bold' ? 700 : 400));
  let boldActive = $derived(weightedFontSelected ? effectiveWeightValue >= 700 : font?.weight === 'Bold');
  let selectedFontPreviewFamily = $derived(selectedFontOption?.cssFamily ?? font?.family ?? 'Arial');
  $effect(() => {
    if (!selectedFontOption) return;
    ensureStoredFontLoaded(selectedFontOption, { allowFeatureBackfill: true, delayMs: 0 });
  });
  let displayedVerticalOffset = $derived(-(position?.offsetY ?? 0));
  let displayedWeightValue = $derived(String(normalizeWeightValue(effectiveWeightValue)));
  let lineColourFallback = $derived(String(textFill?.colour ?? 'FFFFFFFF'));
  let textFillModeValue = $derived.by(() => {
    const value = String(textFill?.mode ?? 'solid');
    return ['solid', 'gradient', 'image', 'texture'].includes(value) ? value : 'solid';
  });
  let textFillGradientPreview = $derived.by(() =>
    textFill?.gradient?.stops?.length >= 2 ? gradientToCSS(textFill.gradient) : 'linear-gradient(90deg, #ffffff, #000000)'
  );
  let selectedFontAxes = $derived(Array.isArray(selectedFontOption?.axes) ? selectedFontOption.axes : []);
  let selectedFontSupportedFeatures = $derived(
    Array.isArray(selectedFontOption?.supportedFeatures) ? selectedFontOption.supportedFeatures : []
  );
  let selectedFontFeatureSupportKnown = $derived(selectedFontOption?.featureSupportKnown === true);
  let editScope = $derived($stateEditScope);
  let fontEditorRenderKey = $derived(
    `${core?.id ?? 'global'}:${textPathPrefix}:${editScope?.mode ?? 'base'}:${editScope?.stateName ?? ''}:${font?.family ?? 'Arial'}:${font?.weightValue ?? font?.weight ?? 400}:${font?.style ?? 'Normal'}`
  );
  let textReadingOrientationValue = $derived.by(() => {
    const value = String(position?.readingOrientation ?? 'ltr');
    return value === 'rtl' || value === 'mirrored' ? value : 'ltr';
  });
  let textFlowModeValue = $derived.by(() => {
    const value = String(position?.flowMode ?? 'rotate');
    return ['rotate', 'line', 'stair', 'arc', 'circle', 'vertical', 'wave', 'zigzag', 'spiral', 'perimeter', 'polyline', 'bezier', 'freehand'].includes(value) ? value : 'rotate';
  });
  let textFlowAngleValue = $derived(resolveFlowAngle(position));
  function sectionKey(name) {
    return `${editorScope}:${core?.id ?? 'global'}:${textPathPrefix}:${name}`;
  }

  function fillLayerCollapseKey(layerId) {
    return `${editorScope}:${core?.id ?? 'global'}:${textPathPrefix}:fill-layer:${layerId}`;
  }

  let textSectionCollapsed = $derived($sectionCollapse[sectionKey('text')] ?? false);
  let fillSectionCollapsed = $derived($sectionCollapse[sectionKey('fill')] ?? false);
  let fontSectionCollapsed = $derived($sectionCollapse[sectionKey('font')] ?? false);
  let typographySectionCollapsed = $derived($sectionCollapse[sectionKey('typography')] ?? false);
  let multilineSectionCollapsed = $derived($sectionCollapse[sectionKey('multiline')] ?? false);
  let positionSectionCollapsed = $derived($sectionCollapse[sectionKey('position')] ?? false);
  let orientationSectionCollapsed = $derived($sectionCollapse[sectionKey('orientation')] ?? false);
  let effectsSectionCollapsed = $derived($sectionCollapse[sectionKey('effects')] ?? false);
  let lineSectionCollapsed = $derived($sectionCollapse[sectionKey('line')] ?? false);
  let reflectionEffectActive = $derived.by(() =>
    textEffects?.reflectionEnabled === true || (textEffects?.reflectionEnabled == null && textEffects?.copyEnabled === true)
  );
  let visibleTypographyFeatureOptions = $derived.by(() => {
    if (dock) return TYPOGRAPHY_FEATURE_OPTIONS;
    if (!selectedFontFeatureSupportKnown) return [];
    return TYPOGRAPHY_FEATURE_OPTIONS.filter((option) =>
      option.tags.some((tag) => selectedFontSupportedFeatures.includes(tag))
    );
  });
  let textDraft = $state('');
  let textDraftSource = $state('');
  // Linked to the control set ('{text.primary}'): show the set's colour, name the token. See
  // BackgroundEditor for the same arrangement and the reasoning.
  let textFillToken = $derived(tokenNameOf(textFill?.colour));
  // And where the set's family patch draws the lettering instead, show that: utils/setSwatchValue.js.
  let documentControl = $derived($selectedControls.find((c) => c?._children?.Core?.id === core?.id) ?? null);
  let setTextFill = $derived(effectiveSwatchColour(documentControl, $activeControlSet, `${textPathPrefix}.Fill.colour`, textFill?.colour ?? 'FFFFFFFF', $controlSetSources));
  let displayTextFillColour = $derived(setTextFill?.fromSet ? setTextFill.value.slice(-6) : resolveColourLiteral(textFill?.colour ?? 'FFFFFFFF', $activeControlSet, 'FFFFFFFF').slice(-6));

  $effect(() => {
    const current = String(text?.content ?? '');
    if (current !== textDraftSource) {
      textDraft = current;
      textDraftSource = current;
    }
  });

  function set(path, value) {
    if (!core?.id) return;
    const scoped = scopeTextPath(path);
    if (multiEditing) {
      updateSelectedProperty(scoped, value);
    } else {
      updateControlProperty(core.id, scoped, value);
    }
  }

  function scopeTextPath(path) {
    const raw = String(path ?? '');
    if (textPathPrefix === 'Text') return raw;
    if (raw === 'Text') return textPathPrefix;
    if (raw.startsWith('Text.')) return `${textPathPrefix}${raw.slice('Text'.length)}`;
    return raw;
  }

  function textFillAssetRequestId(kind) {
    return `componentTextFill:${core?.id ?? 'global'}:${textPathPrefix}:${kind}`;
  }

  function fillProp(name, fallback) {
    return textFill?.[name] ?? fallback;
  }

  function setFillNumber(name, value, step = 1) {
    set(`Text.Fill.${name}`, roundLineValue(value, step));
  }

  function setFillColor(value) {
    let normalized = String(value ?? '').replace(/^#/, '').toUpperCase();
    if (normalized.length === 6) normalized = `FF${normalized}`;
    if (normalized.length !== 8) return;
    set('Text.Fill.colour', normalized);
  }

  function setTextFillDisplayColour(event) {
    setFillColor(event?.target?.value ?? event);
  }

  function handleFillColorSwatch() {
    if (!core?.id) return;
    activateInspectorColorTarget(
      { type: 'control', controlId: core.id, path: scopeTextPath('Text.Fill.colour') },
      String(textFill?.colour ?? 'FFFFFFFF')
    );
  }

  function ensureTextGradient() {
    return ensureFillGradientSeeded({
      fill: textFill,
      defaultGradient: DEFAULT_TEXT_FILL_GRADIENT,
      seedGradient: (seeded) => set('Text.Fill.gradient', seeded),
    });
  }

  function openTextGradientEditor() {
    if (!core?.id || multiEditing) return;
    openFillGradientEditor({
      controlId: core.id,
      targetPath: scopeTextPath('Text.Fill'),
      fill: textFill,
      defaultGradient: DEFAULT_TEXT_FILL_GRADIENT,
      seedGradient: (seeded) => set('Text.Fill.gradient', seeded),
      inspector: true,
    });
  }

  function chooseTextFillAsset(kind) {
    if (!core?.id || multiEditing) return;
    browseImage(textFillAssetRequestId(kind));
  }

  function setTextFillMode(mode) {
    const nextMode = TEXT_FILL_LAYER_ORDER.includes(mode) ? mode : 'solid';
    set('Text.Fill.mode', nextMode);
    set('Text.Fill.gradientEnabled', nextMode === 'gradient');
    set('Text.Fill.imageEnabled', nextMode === 'image');
    set('Text.Fill.textureEnabled', nextMode === 'texture');
    if (nextMode === 'gradient') ensureTextGradient();
  }

  function setTextFillTint(path, value) {
    let normalized = String(value ?? '').replace(/^#/, '').toUpperCase();
    if (normalized.length === 6) normalized = `FF${normalized}`;
    if (normalized.length !== 8) return;
    set(path, normalized);
  }

  const removeImageBrowsedListener = onImageBrowsed((result) => {
    if (!core?.id) return;
    if (result.requestId === textFillAssetRequestId('image')) {
      set('Text.Fill.imageSrc', result.filePath);
      set('Text.Fill.imageEnabled', true);
      set('Text.Fill.mode', 'image');
    } else if (result.requestId === textFillAssetRequestId('texture')) {
      set('Text.Fill.textureSrc', result.filePath);
      set('Text.Fill.textureEnabled', true);
      set('Text.Fill.mode', 'texture');
    }
  });

  onDestroy(removeImageBrowsedListener);

  function caseModeValue() {
    const value = String(font?.caseMode ?? 'normal');
    return ['normal', 'uppercase', 'lowercase', 'title', 'sentence', 'smallcaps'].includes(value) ? value : 'normal';
  }

  function scriptModeValue() {
    const value = String(font?.scriptMode ?? 'normal');
    return ['normal', 'superscript', 'subscript'].includes(value) ? value : 'normal';
  }

  function fontAxisValue(axis) {
    const tag = String(axis?.tag ?? '');
    const explicit = Number(font?.variationAxes?.[tag]);
    if (Number.isFinite(explicit)) return explicit;
    return Number(axis?.default ?? 0);
  }

  function setFontAxis(tag, value) {
    const normalizedTag = String(tag ?? '').slice(0, 4);
    if (!normalizedTag) return;
    set(`Text.Font.variationAxes.${normalizedTag}`, Number(value));
    if (normalizedTag === 'wght') {
      const normalizedWeight = normalizeWeightValue(Number(value));
      set('Text.Font.weightValue', normalizedWeight);
      set('Text.Font.weight', normalizedWeight >= 700 ? 'Bold' : 'Regular');
    }
  }

  function typographyFeatureActive(key) {
    if (key === 'ligatures') return font?.ligatures !== false;
    return font?.[key] === true;
  }

  function toggleTypographyFeature(key) {
    if (key === 'ligatures') {
      set('Text.Font.ligatures', !(font?.ligatures !== false));
      return;
    }
    set(`Text.Font.${key}`, !(font?.[key] === true));
  }

  function flowPointValue(collection, index, axis, fallback) {
    const point = position?.[collection]?.[index];
    return Number(point?.[axis] ?? fallback);
  }

  function setFlowPointValue(collection, index, axis, value) {
    set(`Text.Position.${collection}.${index}.${axis}`, Number(value));
  }

  function normalizeWeightValue(value) {
    const numeric = Number(value);
    if (!Number.isFinite(numeric)) return 400;

    const exact = WEIGHT_OPTIONS.find((option) => option.value === numeric);
    if (exact) return exact.value;

    return WEIGHT_OPTIONS.reduce((closest, option) =>
      Math.abs(option.value - numeric) < Math.abs(closest.value - numeric) ? option : closest
    ).value;
  }

  function angleForOrientation(value) {
    switch (String(value ?? 'horizontal')) {
      case 'rotate90':
        return 90;
      case 'rotate180':
        return 180;
      case 'rotate270':
        return 270;
      default:
        return 0;
    }
  }

  function normalizeAngle(value) {
    const numeric = Number(value);
    if (!Number.isFinite(numeric)) return 0;
    return ((numeric % 360) + 360) % 360;
  }

  function presetOrientationForAngle(value) {
    const normalized = normalizeAngle(value);
    if (Math.abs(normalized - 90) < 0.001) return 'rotate90';
    if (Math.abs(normalized - 180) < 0.001) return 'rotate180';
    if (Math.abs(normalized - 270) < 0.001) return 'rotate270';
    if (Math.abs(normalized) < 0.001) return 'horizontal';
    return '';
  }

  function resolveFlowAngle(positionSection) {
    const explicit = Number(positionSection?.flowAngle);
    if (Number.isFinite(explicit)) return explicit;
    return angleForOrientation(positionSection?.orientation);
  }

  function multilineProp(name, fallback) {
    return multiline?.[name] ?? fallback;
  }

  function multilineWrapModeValue() {
    const value = String(multilineProp('wrapMode', 'word'));
    return value === 'none' || value === 'character' ? value : 'word';
  }

  function multilineOverflowModeValue() {
    return String(multilineProp('overflowMode', 'clip')) === 'ellipsis' ? 'ellipsis' : 'clip';
  }

  function multilineParagraphModeValue() {
    const explicit = String(multilineProp('paragraphMode', ''));
    if (explicit === 'justify') return 'justify';
    if (explicit === 'normal') return 'normal';

    const legacy = String(multilineProp('fillWidthMode', 'none'));
    return legacy === 'justify' || legacy === 'fill' ? 'justify' : 'normal';
  }

  function multilineAlignValue() {
    const value = String(position?.justification ?? 'centred');
    if (value === 'left' || value === 'topLeft' || value === 'bottomLeft') return 'left';
    if (value === 'right' || value === 'topRight' || value === 'bottomRight') return 'right';
    return 'centred';
  }

  function setMultilineAlign(value) {
    const current = String(position?.justification ?? 'centred');
    const align = value === 'left' || value === 'right' ? value : 'centred';

    if (current === 'top' || current === 'topLeft' || current === 'topRight') {
      set('Text.Position.justification', align === 'left' ? 'topLeft' : (align === 'right' ? 'topRight' : 'top'));
      return;
    }

    if (current === 'bottom' || current === 'bottomLeft' || current === 'bottomRight') {
      set('Text.Position.justification', align === 'left' ? 'bottomLeft' : (align === 'right' ? 'bottomRight' : 'bottom'));
      return;
    }

    set('Text.Position.justification', align === 'left' ? 'left' : (align === 'right' ? 'right' : 'centred'));
  }

  function multilineFitModeValue() {
    return String(multilineProp('fitMode', 'none')) === 'shrink' ? 'shrink' : 'none';
  }

  function multilineLastLineAlignValue() {
    const value = String(multilineProp('lastLineAlign', 'inherit'));
    return ['inherit', 'left', 'centred', 'right'].includes(value) ? value : 'inherit';
  }

  function setMultilineNumber(name, value, step = 0.1, min = Number.NEGATIVE_INFINITY) {
    const numeric = Math.max(min, roundLineValue(value, step));
    set(`Text.Multiline.${name}`, numeric);
  }

  function commitTextDraft() {
    const nextValue = String(textDraft ?? '');
    textDraftSource = nextValue;
    set('Text.content', nextValue);
  }

  function handleTextDraftKeydown(event) {
    if ((event.ctrlKey || event.metaKey) && event.key === 'Enter') {
      event.preventDefault();
      commitTextDraft();
    }
  }

  function setFontFamily(event) {
    const family = event.target.value;
    set('Text.Font.family', family);

    const nextFontOption = $fontChoices.find((option) => option.value === family)
      ?? $fontChoices.find((option) => option.family === family)
      ?? null;

    if (nextFontOption?.supportsWeight === true) {
      const normalizedWeight = normalizeWeightValue(effectiveWeightValue);
      set('Text.Font.weightValue', normalizedWeight);
      set('Text.Font.weight', normalizedWeight >= 700 ? 'Bold' : 'Regular');
    }
  }

  function toggleBold() {
    if (weightedFontSelected) {
      const nextWeight = effectiveWeightValue >= 700 ? 400 : 700;
      set('Text.Font.weightValue', nextWeight);
      set('Text.Font.weight', nextWeight >= 700 ? 'Bold' : 'Regular');
      return;
    }

    set('Text.Font.weight', font?.weight === 'Bold' ? 'Regular' : 'Bold');
    set('Text.Font.weightValue', font?.weight === 'Bold' ? 400 : 700);
  }

  function toggleItalic() {
    set('Text.Font.style', font?.style === 'Italic' ? 'Normal' : 'Italic');
  }

  function toggleUnderline() {
    set('Text.Font.underline', !(font?.underline === true));
  }

  function toggleStrikethrough() {
    set('Text.Font.strikethrough', !(font?.strikethrough === true));
  }

  function toggleOverline() {
    set('Text.Font.overline', !(font?.overline === true));
  }

  function lineProp(name, fallback) {
    return font?.[name] ?? fallback;
  }

  function roundLineValue(value, step = 0.5) {
    const numeric = Number(value);
    if (!Number.isFinite(numeric) || step <= 0) return 0;
    return Math.round(numeric / step) * step;
  }

  function setLineNumber(name, value) {
    set(`Text.Font.${name}`, roundLineValue(value));
  }

  function lineLayerValue(kind) {
    return String(lineProp(`${kind}Layer`, 'back'));
  }

  function setLineLayer(kind, value) {
    set(`Text.Font.${kind}Layer`, value === 'front' ? 'front' : 'back');
  }

  function lineBaseYOffset(kind) {
    const halfFontSize = Number(font?.size ?? 12) / 2;
    if (kind === 'underline') return halfFontSize;
    if (kind === 'overline') return -halfFontSize;
    return 0;
  }

  function displayedLineY(kind) {
    return roundLineValue(-(lineBaseYOffset(kind) + Number(lineProp(`${kind}Offset`, 0))));
  }

  function setDisplayedLineY(kind, value) {
    setLineNumber(`${kind}Offset`, roundLineValue(-Number(value) - lineBaseYOffset(kind)));
  }

  function componentInlineHalfExtent() {
    const preset = presetOrientationForAngle(textFlowAngleValue);
    const vertical = textFlowModeValue === 'rotate' && (preset === 'rotate90' || preset === 'rotate270');
    return Number(vertical ? (transform?.height ?? 0) : (transform?.width ?? 0)) / 2;
  }

  function displayedLineLeft(name) {
    if (textFlowModeValue !== 'rotate') {
      return roundLineValue(Math.max(0, Number(lineProp(name, 0))));
    }
    return roundLineValue(Number(lineProp(name, 0)) - componentInlineHalfExtent());
  }

  function setDisplayedLineLeft(name, value) {
    if (textFlowModeValue !== 'rotate') {
      setLineNumber(name, Math.max(0, roundLineValue(Number(value))));
      return;
    }
    setLineNumber(name, roundLineValue(Number(value) + componentInlineHalfExtent()));
  }

  function displayedLineRight(name) {
    if (textFlowModeValue !== 'rotate') {
      return roundLineValue(Math.max(0, Number(lineProp(name, 0))));
    }
    return roundLineValue(componentInlineHalfExtent() - Number(lineProp(name, 0)));
  }

  function setDisplayedLineRight(name, value) {
    if (textFlowModeValue !== 'rotate') {
      setLineNumber(name, Math.max(0, roundLineValue(Number(value))));
      return;
    }
    setLineNumber(name, roundLineValue(componentInlineHalfExtent() - Number(value)));
  }

  function measureTextWidth() {
    if (typeof document === 'undefined') return Number(transform?.width ?? 0);

    const fontSize = Number(font?.size ?? 12);
    const fontStyle = font?.style === 'Italic' ? 'italic' : 'normal';
    const fontWeight = Number(font?.weightValue ?? (font?.weight === 'Bold' ? 700 : 400));
    const fontFamily = selectedFontPreviewFamily ?? font?.family ?? 'Arial';
    const letterSpacing = Number(font?.letterSpacing ?? 0);
    const content = String(text?.content ?? '');

    const context = measuringContext(`${fontStyle} ${fontWeight} ${fontSize}px "${fontFamily}"`);
    if (!context) return Number(transform?.width ?? 0);
    const metrics = context.measureText(content);
    const spacingWidth = Math.max(0, content.length - 1) * letterSpacing;
    return metrics.width + spacingWidth;
  }

  function fitLineToLeftBorder(kind) {
    setLineNumber(`${kind}InsetLeft`, 0);
  }

  function fitLineToWordWidth(kind) {
    if (textFlowModeValue !== 'rotate') {
      setLineNumber(`${kind}InsetLeft`, 0);
      setLineNumber(`${kind}InsetRight`, 0);
      return;
    }
    const halfWidth = roundLineValue(measureTextWidth() / 2);
    setDisplayedLineLeft(`${kind}InsetLeft`, -halfWidth);
    setDisplayedLineRight(`${kind}InsetRight`, halfWidth);
  }

  function fitLineToRightBorder(kind) {
    setLineNumber(`${kind}InsetRight`, 0);
  }

  function setLineColor(name, value) {
    let normalized = String(value ?? '').replace(/^#/, '').toUpperCase();
    if (normalized.length === 6) normalized = `FF${normalized}`;
    if (normalized.length !== 8) return;
    set(`Text.Font.${name}`, normalized);
  }

  function handleLineColorSwatch(name) {
    if (!core?.id) return;
    activateInspectorColorTarget(
      { type: 'control', controlId: core.id, path: scopeTextPath(`Text.Font.${name}`) },
      String(lineProp(name, lineColourFallback))
    );
  }


  function toggleTextEffect(name) {
    set(`Text.Effects.${name}`, !(textEffects?.[name] === true));
  }

  function toggleReflectionEffect() {
    set('Text.Effects.reflectionEnabled', !reflectionEffectActive);
  }


  function normalizeColorValue(value, fallback = 'FFFFFFFF') {
    let normalized = String(value ?? '').replace(/^#/, '').toUpperCase();
    if (normalized.length === 6) normalized = `FF${normalized}`;
    if (normalized.length === 8) return normalized;
    return fallback;
  }

  function reflectionDisplayAngleFromStored(value, fallback = 180) {
    const numeric = Number(value);
    if (!Number.isFinite(numeric)) return fallback;
    return normalizeAngle(numeric + 90);
  }

  function reflectionStoredAngleFromDisplay(value) {
    return normalizeAngle(Number(value) - 90);
  }

  function reflectionProp(name, fallback) {
    const explicit = textEffects?.[name];
    if (explicit != null) {
      if (name === 'reflectionAngle') return reflectionDisplayAngleFromStored(explicit, fallback);
      return explicit;
    }

    if (name === 'reflectionAngle') {
      const x = Number(textEffects?.copyOffsetX ?? 0);
      const y = Number(textEffects?.copyOffsetY ?? 0);
      if (Math.hypot(x, y) > 0.001) return normalizeAngle(((Math.atan2(y, x) * 180 / Math.PI) + 360) % 360 + 90);
    }

    if (name === 'reflectionDistance') {
      const x = Number(textEffects?.copyOffsetX ?? 0);
      const y = Number(textEffects?.copyOffsetY ?? 0);
      const distance = Math.hypot(x, y);
      if (distance > 0.001) return distance;
    }

    if (name === 'reflectionBlur' && textEffects?.copyBlur != null) {
      return textEffects.copyBlur;
    }

    if (name === 'reflectionColour' && textEffects?.copyColour != null) {
      return normalizeColorValue(textEffects.copyColour, fallback);
    }

    return fallback;
  }

  function reflectionColorValue() {
    return normalizeColorValue(reflectionProp('reflectionColour', lineColourFallback), lineColourFallback);
  }

  function reflectionFadeModeValue() {
    const value = String(reflectionProp('reflectionFadeMode', 'none'));
    return value === 'in' || value === 'out' ? value : 'none';
  }

  function reflectionFadeModeLabel() {
    const mode = reflectionFadeModeValue();
    if (mode === 'in') return 'Fade In';
    if (mode === 'out') return 'Fade Out';
    return 'None';
  }

  function cycleReflectionFadeMode() {
    const mode = reflectionFadeModeValue();
    const next = mode === 'none' ? 'in' : (mode === 'in' ? 'out' : 'none');
    set('Text.Effects.reflectionFadeMode', next);
  }

  function selectAll(event) {
    event.target.select();
  }

  function setFontWeight(event) {
    const weightValue = Number(event.target.value);
    if (!Number.isFinite(weightValue)) return;
    set('Text.Font.weightValue', weightValue);
    set('Text.Font.weight', weightValue >= 700 ? 'Bold' : 'Regular');
  }

  function setJustification(value) {
    set('Text.Position.justification', value);
  }

  function setReadingOrientation(value) {
    set('Text.Position.readingOrientation', value === 'rtl' || value === 'mirrored' ? value : 'ltr');
  }

  function setFlowMode(value) {
    set('Text.Position.flowMode', FLOW_MODE_OPTIONS.some((option) => option.value === value) ? value : 'rotate');
  }

  function setFlowAngle(value) {
    const numeric = Number(value);
    if (!Number.isFinite(numeric)) return;
    set('Text.Position.flowAngle', numeric);
    const preset = presetOrientationForAngle(numeric);
    if (preset) set('Text.Position.orientation', preset);
  }

  function resetPosition() {
    set('Text.Position.justification', 'centred');
    set('Text.Position.offsetX', 0);
    set('Text.Position.offsetY', 0);
  }
</script>

<!--
  The way into the dock tabs that cover these sections, in PropertySection's `tools` slot.

  Type, Flow and Effects each have a tab now, and until this button existed none of them could be
  reached from here — the only way in was to find the tab in the dock strip yourself and press "Use
  selection". See utils/dockOpeners.js for why the handoff is two halves rather than one.

  Three snippets rather than one because the target carries a DOMAIN: Font Settings, Typography and
  Multiline are the Type tab's "type" half, Flow is its "flow" half, and Effects is the Effects
  tab's "text" domain. One snippet with a computed domain would have to know which section rendered
  it, which a snippet does not.
-->
{#snippet openType()}
  <OpenInDock tab="type" controlId={core?.id ?? ''} domain="type" what="this text's typography" compact />
{/snippet}
{#snippet openFlow()}
  <OpenInDock tab="type" controlId={core?.id ?? ''} domain="flow" what="this text's flow" compact />
{/snippet}
{#snippet openTextEffects()}
  <OpenInDock tab="type" controlId={core?.id ?? ''} domain="effects" what="these text effects" compact />
{/snippet}

{#snippet spacingFields()}
        <PropertyCell label="Word Spacing" span={1} compact hint="Adjust spacing added to each whitespace character in pixels.">
          <NumberCell
            label="Word"
            value={font?.wordSpacing ?? 0}
            step={0.5}
            defaultValue={0}
            onchange={(value) => set('Text.Font.wordSpacing', value)}
          />
        </PropertyCell>

        <PropertyCell label="Letter Spacing" span={1} compact hint="Adjust spacing between characters in pixels">
          <NumberCell
            label="Letter"
            value={font?.letterSpacing ?? 0}
            step={0.5}
            defaultValue={0}
            onchange={(value) => set('Text.Font.letterSpacing', value)}
          />
        </PropertyCell>

{/snippet}
{#snippet textBasics()}
<PropertySection
      title="Text"
      icon={Pencil}
      collapsed={dock ? false : textSectionCollapsed}
      ontoggle={(value) => setCollapsed(sectionKey('text'), value)}
    >
      {#if isPlainLabel && !dock}
        <PropertyCell label="Shows" span={4} hint="Its own words, or something of a control: its value as it prints it, its name, the ends of its range, its unit, a range's start or end. It follows the control as it changes.">
          <div class="shows-row">
            <select class="val" aria-label="Shows" value={shownKind} onchange={(event) => setShows(event.currentTarget.value)}>
              {#each LABEL_SHOWS as [value, words] (value)}<option {value}>{words}</option>{/each}
            </select>
            {#if shownKind}
              <select class="val" aria-label="Of control" value={shownSourceId} onchange={(event) => setShownSource(event.currentTarget.value)}>
                {#if !shownSourceId}<option value="">Choose a control</option>{/if}
                {#each sourceChoices as entry (entry.id)}<option value={entry.id}>{entry.name}</option>{/each}
              </select>
            {/if}
          </div>
        </PropertyCell>
        <PropertyCell label="Attached to" span={4} hint="A Label attached to a control moves, copies and deletes with it. Detached, it stays where it is and keeps showing what it showed.">
          {#if attachedId}
            <div class="attached-row">
              <span class="attached-name">{attachedName || attachedId}</span>
              <span class="attached-note">moves, copies and deletes with it</span>
              <button class="style-btn" onclick={detach}>Detach</button>
            </div>
          {:else}
            <select class="val" aria-label="Attach to" value="" onchange={(event) => attachTo(event.currentTarget.value)}>
              <option value="">Nothing</option>
              {#each sourceChoices as entry (entry.id)}<option value={entry.id}>{entry.name}</option>{/each}
            </select>
          {/if}
        </PropertyCell>
      {/if}
      <PropertyCell label={shownKind ? `Text (from ${String(panelIndex.get(shownSourceId)?._children?.Core?.name ?? '').trim() || 'the control'})` : 'Text'} span={4} hint="The text content displayed by this component">
        <div class="text-edit-row">
          {#if shownKind}
            <textarea class="text-input" value={shownWords} rows="1" disabled aria-label="Shown text"></textarea>
          {:else}
            <textarea
              class="text-input"
              data-tour="text-content"
              bind:value={textDraft}
              rows="1"
              onfocus={selectAll}
              onblur={commitTextDraft}
              onkeydown={handleTextDraftKeydown}
            ></textarea>
            <button class="style-btn text-accept-btn" onclick={commitTextDraft}>OK</button>
          {/if}
        </div>
      </PropertyCell>
      {#if !dock && String(core?.controlType ?? '') === 'Label'}
        <PropertyCell label="Editable" span={1} hint="Let the user edit this label's text at runtime. Required before an LCD 'edit' zone can rewrite it.">
          <PropertyToggle value={text?.editable === true} onchange={(next) => set('Text.editable', next)} />
        </PropertyCell>
      {/if}
    </PropertySection>
{/snippet}
{#snippet fontBasics()}
{#key fontEditorRenderKey}
      <PropertySection
        title="Font Settings"
        icon={Type}
        collapsed={dock ? false : fontSectionCollapsed}
        ontoggle={(value) => setCollapsed(sectionKey('font'), value)}
        tools={dock ? undefined : openType}
      >
        <PropertyCell label="Font" span={2} path={`${textPathPrefix}.Font.family`} hint="Choose the font family for this text">
          <select
            class="text-select"
            style={`font-family:'${selectedFontPreviewFamily}'`}
            value={font?.family ?? 'Arial'}
            onchange={setFontFamily}
          >
            {#each $fontChoices as option}
              <option value={option.value} style={`font-family:'${option.cssFamily ?? option.value}'`}>{option.label}</option>
            {/each}
          </select>
        </PropertyCell>

        <PropertyCell label="Size" span={1} compact hint="Font size in pixels">
          <NumberCell
            label="Size"
            value={font?.size ?? 12}
            min={1}
            step={1}
            defaultValue={12}
            onchange={(value) => set('Text.Font.size', value)}
          />
        </PropertyCell>

        <PropertyCell
          label="Weight"
          span={2}
          disabled={!weightedFontSelected}
          hint={weightedFontSelected
            ? 'Choose a font weight for weight-capable fonts'
            : 'This font does not expose variable weight options'}
        >
          <select
            class="text-select"
            value={displayedWeightValue}
            onchange={setFontWeight}
            disabled={!weightedFontSelected}
          >
            {#each WEIGHT_OPTIONS as option}
              <option value={String(option.value)}>{option.label}</option>
            {/each}
          </select>
        </PropertyCell>

        <PropertyCell label="Typeface" span={2} hint="Quick typeface styling toggles">
          <div class="style-row">
            <button class="style-btn" class:active={boldActive} title="Bold" onclick={toggleBold}>
              <Bold size={14} strokeWidth={1.8} />
            </button>
            <button class="style-btn" class:active={font?.style === 'Italic'} title="Italic" onclick={toggleItalic}>
              <Italic size={14} strokeWidth={1.8} />
            </button>
          </div>
        </PropertyCell>

        {#if !dock}
          {@render spacingFields()}
        {:else}
          <PropertyCell label="Colour" span={2} path={`${textPathPrefix}.Fill.colour`} hint="Text fill colour; click the swatch to open the colour editor.">
            <PropertyColor value={String(textFill?.colour ?? 'FFFFFFFF')} onchange={setFillColor} onswatchclick={handleFillColorSwatch} />
          </PropertyCell>
        {/if}
      </PropertySection>
    {/key}
{/snippet}

{#if text}
  <div class="text-editor-sections" class:dock-editor={dock}>
    {#if dock}
      <div class="dock-basics">
        <div class="dock-content">{@render textBasics()}</div>
        <div class="dock-font">{@render fontBasics()}</div>
      </div>
      <div class="dock-tabs" role="tablist" aria-label="Text property groups">
        {#each dockGroups as group, index}
          <button type="button" role="tab" id={'text-dock-tab-' + group} aria-controls="text-dock-fields" aria-selected={dockGroup === group} tabindex={dockGroup === group ? 0 : -1}
            class:active={dockGroup === group} onclick={() => { dockGroup = group; }} onkeydown={(event) => dockTabKeydown(event, index)}>{group}</button>
        {/each}
      </div>
    {:else}
      {@render textBasics()}
      {@render fontBasics()}
    {/if}
    <div class="text-fields" class:dock-fields={dock} id={dock ? 'text-dock-fields' : undefined} role={dock ? 'tabpanel' : undefined} aria-labelledby={dock ? 'text-dock-tab-' + dockGroup : undefined}>
      {#if !dock || dockGroup === 'type'}
        <div class="text-group" class:dock-group={dock}>
          {#if dock}
      <PropertySection title="Spacing & editing" icon={Pencil}>
              {@render spacingFields()}
              {#if String(core?.controlType ?? '') === 'Label'}
                <PropertyCell label="Editable" span={2} hint="Allow the label text to be edited at runtime."><PropertyToggle value={text?.editable === true} onchange={(value) => set('Text.editable', value)} /></PropertyCell>
              {/if}
              <PropertyCell label="Line Height" span={4} compact><NumberCell label="Line H" value={Math.max(0.5, Number(multilineProp('lineHeight', 1.2)))} min={0.5} step={0.1} onchange={(v) => setMultilineNumber('lineHeight', v, 0.1, 0.5)} /></PropertyCell>
            </PropertySection>
          {/if}
          <PropertySection
      title="Typography"
      icon={CaseSensitive}
      collapsed={typographySectionCollapsed}
      ontoggle={(value) => setCollapsed(sectionKey('typography'), value)}
      tools={dock ? undefined : openType}
    >
      <PropertyCell label="Case" span={2} hint="Apply text case transforms including title, sentence, and small caps modes.">
        <select class="text-select" value={caseModeValue()} onchange={(event) => set('Text.Font.caseMode', event.target.value)}>
          {#each TEXT_CASE_OPTIONS as option (option.value)}
            <option value={option.value}>{option.label}</option>
          {/each}
        </select>
      </PropertyCell>

      <PropertyCell label="Script" span={1} hint="Shift the text into superscript or subscript styling.">
        <select class="text-select" value={scriptModeValue()} onchange={(event) => set('Text.Font.scriptMode', event.target.value)}>
          {#each TEXT_SCRIPT_OPTIONS as option (option.value)}
            <option value={option.value}>{option.label}</option>
          {/each}
        </select>
      </PropertyCell>

      <PropertyCell label="Baseline" span={1} compact hint="Additional baseline shift in pixels. Positive raises the text.">
        <NumberCell
          label="Base"
          value={Number(font?.baselineShift ?? 0)}
          step={0.5}
          defaultValue={0}
          onchange={(value) => set('Text.Font.baselineShift', value)}
        />
      </PropertyCell>

      <PropertyCell label="Features" span={4} hint="OpenType feature toggles for ligatures, alternates, figures, fractions, and slashed zero.">
        {#if visibleTypographyFeatureOptions.length > 0}
          <div class="effect-toggle-grid">
            {#each visibleTypographyFeatureOptions as option}
              <button class="style-btn" class:active={typographyFeatureActive(option.key)} onclick={() => toggleTypographyFeature(option.key)}>
                {option.label}
              </button>
            {/each}
          </div>
        {:else if selectedFontFeatureSupportKnown}
          <div class="feature-note">No supported OpenType feature toggles were detected for this font.</div>
        {:else}
          <div class="feature-note">OpenType feature support is unavailable for this font.</div>
        {/if}
      </PropertyCell>

      {#if selectedFontAxes.length > 0}
        {#each selectedFontAxes as axis}
          <PropertyCell
            label={axis.tag.toUpperCase()}
            span={1}
            compact
            hint={`${axis.tag.toUpperCase()} variable-font axis (${axis.min} to ${axis.max}).`}
          >
            <NumberCell
              label={axis.tag.toUpperCase()}
              value={fontAxisValue(axis)}
              min={Number(axis.min)}
              max={Number(axis.max)}
              step={axis.tag === 'slnt' ? 1 : 1}
              defaultValue={Number(axis.default ?? 0)}
              onchange={(value) => setFontAxis(axis.tag, value)}
            />
          </PropertyCell>
        {/each}
      {/if}
    </PropertySection>
        </div>
      {/if}
      {#if !dock || dockGroup === 'layout'}
        <div class="text-group" class:dock-group={dock}><PropertySection
      title="Multiline"
      icon={TextAlignJustify}
      collapsed={multilineSectionCollapsed}
      ontoggle={(value) => setCollapsed(sectionKey('multiline'), value)}
      tools={dock ? undefined : openType}
    >
      <PropertyCell
        label="Wrap"
        span={1}
        disabled={textFlowModeValue !== 'rotate'}
        hint={textFlowModeValue === 'rotate'
          ? 'Choose how text should break onto multiple lines inside the component width.'
          : 'Wrap modes currently apply to normal block text. Flow modes keep the explicit line breaks only.'}
      >
        <select
          class="text-select"
          value={multilineWrapModeValue()}
          onchange={(event) => set('Text.Multiline.wrapMode', event.target.value)}
          disabled={textFlowModeValue !== 'rotate'}
        >
          <option value="word">Word</option>
          <option value="character">Character</option>
          <option value="none">None</option>
        </select>
      </PropertyCell>

      <PropertyCell
        label="Align"
        span={1}
        disabled={textFlowModeValue !== 'rotate'}
        hint={textFlowModeValue === 'rotate'
          ? 'Align each text line to the left, centre, or right edge of the component, like a normal paragraph editor.'
          : 'Line alignment currently applies to normal block text.'}
      >
        <select
          class="text-select"
          value={multilineAlignValue()}
          onchange={(event) => setMultilineAlign(event.target.value)}
          disabled={textFlowModeValue !== 'rotate'}
        >
          <option value="left">Left</option>
          <option value="centred">Center</option>
          <option value="right">Right</option>
        </select>
      </PropertyCell>

      <PropertyCell
        label="Paragraph"
        span={1}
        disabled={textFlowModeValue !== 'rotate'}
        hint={textFlowModeValue === 'rotate'
          ? 'Justify wrapped paragraph lines to both left and right edges. The last line keeps the chosen alignment.'
          : 'Paragraph justification currently applies to normal block text.'}
      >
        <select
          class="text-select"
          value={multilineParagraphModeValue()}
          onchange={(event) => {
            const nextValue = event.target.value === 'justify' ? 'justify' : 'normal';
            set('Text.Multiline.paragraphMode', nextValue);
            set('Text.Multiline.fillWidthMode', nextValue === 'justify' ? 'justify' : 'none');
          }}
          disabled={textFlowModeValue !== 'rotate'}
        >
          <option value="normal">Normal</option>
          <option value="justify">Justify</option>
        </select>
      </PropertyCell>

      <PropertyCell
        label="Overflow"
        span={1}
        disabled={textFlowModeValue !== 'rotate'}
        hint={textFlowModeValue === 'rotate'
          ? 'Clip overflowing text or trim the last visible line with an ellipsis.'
          : 'Overflow handling currently applies to normal block text.'}
      >
        <select
          class="text-select"
          value={multilineOverflowModeValue()}
          onchange={(event) => set('Text.Multiline.overflowMode', event.target.value)}
          disabled={textFlowModeValue !== 'rotate'}
        >
          <option value="clip">Clip</option>
          <option value="ellipsis">Ellipsis</option>
        </select>
      </PropertyCell>

      <PropertyCell
        label="Justify Last"
        span={1}
        disabled={textFlowModeValue !== 'rotate' || multilineParagraphModeValue() !== 'justify'}
        hint="When enabled, the final visible line is justified too instead of keeping the selected alignment."
      >
        <select
          class="text-select"
          value={multilineProp('justifyLastLine', false) === true ? 'yes' : 'no'}
          onchange={(event) => set('Text.Multiline.justifyLastLine', event.target.value === 'yes')}
          disabled={textFlowModeValue !== 'rotate' || multilineParagraphModeValue() !== 'justify'}
        >
          <option value="no">No</option>
          <option value="yes">Yes</option>
        </select>
      </PropertyCell>

      <PropertyCell
        label="Last Line"
        span={1}
        disabled={textFlowModeValue !== 'rotate'}
        hint="Override the last visible line alignment when the paragraph is not justified, or when Justify Last is off."
      >
        <select
          class="text-select"
          value={multilineLastLineAlignValue()}
          onchange={(event) => set('Text.Multiline.lastLineAlign', event.target.value)}
          disabled={textFlowModeValue !== 'rotate'}
        >
          <option value="inherit">Inherit</option>
          <option value="left">Left</option>
          <option value="centred">Center</option>
          <option value="right">Right</option>
        </select>
      </PropertyCell>

      <PropertyCell
        label="Max Lines"
        span={1}
        compact
        disabled={textFlowModeValue !== 'rotate'}
        hint={textFlowModeValue === 'rotate'
          ? 'Limit the number of visible wrapped lines. Set to 0 for unlimited.'
          : 'Line limiting currently applies to normal block text.'}
      >
        <NumberCell
          label="Lines"
          value={Math.max(0, Number(multilineProp('maxLines', 0)))}
          min={0}
          step={1}
          defaultValue={0}
          onchange={(value) => set('Text.Multiline.maxLines', Math.max(0, Math.round(Number(value) || 0)))}
          disabled={textFlowModeValue !== 'rotate'}
        />
      </PropertyCell>

      <PropertyCell
        label="Fit"
        span={1}
        disabled={textFlowModeValue !== 'rotate'}
        hint={textFlowModeValue === 'rotate'
          ? 'Shrink the whole text block uniformly until it fits the component bounds.'
          : 'Fit currently applies to normal block text.'}
      >
        <select
          class="text-select"
          value={multilineFitModeValue()}
          onchange={(event) => set('Text.Multiline.fitMode', event.target.value)}
          disabled={textFlowModeValue !== 'rotate'}
        >
          <option value="none">None</option>
          <option value="shrink">Shrink</option>
        </select>
      </PropertyCell>

      <PropertyCell label="Line Height" span={4} compact hint="Multiplier applied to the font size when spacing lines vertically.">
        <NumberCell
          label="Line H"
          value={Math.max(0.5, Number(multilineProp('lineHeight', 1.2)))}
          min={0.5}
          step={0.1}
          defaultValue={1.2}
          onchange={(value) => setMultilineNumber('lineHeight', value, 0.1, 0.5)}
        />
      </PropertyCell>
    </PropertySection>
<PropertySection
      title="Position"
      icon={Crosshair}
      collapsed={positionSectionCollapsed}
      ontoggle={(value) => setCollapsed(sectionKey('position'), value)}
    >
      <PropertyCell label="Position" span={2} hint="Anchor the text inside the component bounds">
        <div class="position-picker-wrap">
          <AlignmentPicker
            value={position?.justification ?? 'centred'}
            options={TEXT_POSITION_OPTIONS}
            onchange={setJustification}
          />
        </div>
      </PropertyCell>

      {#if dock}
        <PropertyCell label="Orientation" span={2} hint="Set the text block orientation.">
          <select class="text-select" value={position?.orientation ?? 'horizontal'} onchange={(event) => setFlowAngle(angleForOrientation(event.target.value))}>
            <option value="horizontal">Horizontal</option>
            <option value="rotate90">90°</option>
            <option value="rotate180">180°</option>
            <option value="rotate270">270°</option>
            {#if position?.orientation && !['horizontal', 'rotate90', 'rotate180', 'rotate270'].includes(position.orientation)}<option value={position.orientation}>{position.orientation}</option>{/if}
          </select>
        </PropertyCell>
      {/if}

      <PropertyCell label="Offset" span={2} hint="Horizontal uses left minus / right plus. Vertical uses up plus / down minus.">
        <div class="offset-panel">
          <div class="offset-row">
            <span class="offset-label">H</span>
            <NumberCell
              value={position?.offsetX ?? 0}
              step={1}
              onchange={(value) => set('Text.Position.offsetX', value)}
            />
          </div>
          <div class="offset-row">
            <span class="offset-label">V</span>
            <NumberCell
              value={displayedVerticalOffset}
              step={1}
              onchange={(value) => set('Text.Position.offsetY', -value)}
            />
          </div>
          <button class="reset-btn" onclick={resetPosition}>Reset</button>
        </div>
      </PropertyCell>
    </PropertySection></div>
      {/if}
      {#if !dock || dockGroup === 'fill'}
        <div class="text-group" class:dock-group={dock}><PropertySection
      title="Fill"
      icon={PaintBucket}
      collapsed={fillSectionCollapsed}
      ontoggle={(value) => setCollapsed(sectionKey('fill'), value)}
    >
      <PropertyCell label="Fill" span={4} hint="Choose the active text fill layer.">
        <div class="bg-layer-buttons">
          {#each TEXT_FILL_LAYER_ORDER as layerId (layerId)}
            {@const Icon = TEXT_FILL_LAYER_ICONS[layerId]}
            <button
              class="bg-layer-btn"
              class:active={textFillModeValue === layerId}
              title={`Activate ${TEXT_FILL_LAYER_LABELS[layerId]} text fill`}
              onclick={() => setTextFillMode(layerId)}
              oncontextmenu={(event) => {
                event.preventDefault();
                setTextFillMode(layerId);
              }}
            >
              <Icon size={14} strokeWidth={1.5} />
              <span class="bg-layer-label">{TEXT_FILL_LAYER_LABELS[layerId]}</span>
            </button>
          {/each}
        </div>
      </PropertyCell>
    </PropertySection>

    {#if textFillModeValue === 'solid'}
      <PropertySection
        title="Solid"
        icon={Droplet}
        collapsed={$sectionCollapse[fillLayerCollapseKey('solid')] ?? false}
        ontoggle={(value) => setCollapsed(fillLayerCollapseKey('solid'), value)}
      >
        <PropertyCell label="Colour" span={2} path={`${textPathPrefix}.Fill.colour`} hint="The text fill colour. The swatch opens it in the display panel.">
          <div class="color-input">
            <button class="mini-swatch" title={setTextFill?.fromSet ? 'Inherited from the control set. Picking a colour overrides it.' : 'Pick colour'} style={`background:#${displayTextFillColour}`} onclick={handleFillColorSwatch}></button>
            <input class="val" type="text" value={displayTextFillColour} onfocus={selectAll} onchange={setTextFillDisplayColour} />
          </div>
          {#if textFillToken}
            <span class="token-chip" title={`Follows the panel's control set (${textFillToken}). Typing a colour overrides the link for this property.`}>{textFillToken}</span>
          {/if}
        </PropertyCell>
        <PropertyCell label="Fill Order" span={2} hint="Paint order among the text fill layers. Lower paints first.">
          <NumberCell value={Number(fillProp('order', 50))} step={1} onchange={(value) => setFillNumber('order', value, 1)} />
        </PropertyCell>
      </PropertySection>
    {/if}

    {#if textFillModeValue === 'gradient'}
      <PropertySection
        title="Gradient"
        icon={Blend}
        collapsed={$sectionCollapse[fillLayerCollapseKey('gradient')] ?? false}
        ontoggle={(value) => setCollapsed(fillLayerCollapseKey('gradient'), value)}
      >
        <PropertyCell label="Preview" span={1} hint="The gradient as it will paint. Click to edit it in the display panel.">
          <button class="bg-swatch" style={`background:${textFillGradientPreview}`} title="Edit gradient" onclick={openTextGradientEditor}></button>
        </PropertyCell>
        <PropertyCell label="Gradient" span={3} hint="Edit the stops, angle and shape in the display panel.">
          <div class="asset-row">
            <button class="action-btn" onclick={openTextGradientEditor}>Edit</button>
            <span class="hint-text">Display Panel → Gradient</span>
          </div>
        </PropertyCell>
        <PropertyCell label="Name" span={2} hint="A label for this gradient, for your own reference.">
          <input class="val" type="text" value={String(fillProp('gradientName', ''))} placeholder="Unnamed" onfocus={selectAll} onchange={(event) => set('Text.Fill.gradientName', event.target.value)} />
        </PropertyCell>
        <PropertyCell label="Fill Order" span={2} hint="Paint order among the text fill layers. Lower paints first.">
          <NumberCell value={Number(fillProp('order', 50))} step={1} onchange={(value) => setFillNumber('order', value, 1)} />
        </PropertyCell>
      </PropertySection>
    {/if}

    {#if textFillModeValue === 'image'}
      <PropertySection
        title="Image"
        icon={ImageIcon}
        collapsed={$sectionCollapse[fillLayerCollapseKey('image')] ?? false}
        ontoggle={(value) => setCollapsed(fillLayerCollapseKey('image'), value)}
      >
        <div class="bg-file-row">
          <button class="bg-browse-btn" title="Browse..." onclick={() => chooseTextFillAsset('image')}>...</button>
          <input class="val" type="text" value={String(fillProp('imageSrc', ''))} placeholder="No image selected" readonly />
        </div>
      </PropertySection>
      {#if !($sectionCollapse[fillLayerCollapseKey('image')] ?? false)}
        <PropertySection title="Image Geometry" icon={Move}>
          <PropertyCell label="Fit" span={2} hint="How the image should fit inside the text fill area.">
            <select class="text-select" value={String(fillProp('imageFit', 'cover'))} onchange={(event) => set('Text.Fill.imageFit', event.target.value)}>
              <option value="cover">Cover</option>
              <option value="contain">Contain</option>
              <option value="fill">Fill</option>
            </select>
          </PropertyCell>
          <PropertyCell label="Offset X" span={1} compact hint="Horizontal offset of the image fill.">
            <NumberCell label="X" value={Number(fillProp('imageOffsetX', 0))} step={1} defaultValue={0} onchange={(value) => set('Text.Fill.imageOffsetX', value)} />
          </PropertyCell>
          <PropertyCell label="Offset Y" span={1} compact hint="Vertical offset of the image fill.">
            <NumberCell label="Y" value={Number(fillProp('imageOffsetY', 0))} step={1} defaultValue={0} onchange={(value) => set('Text.Fill.imageOffsetY', value)} />
          </PropertyCell>
        </PropertySection>

        <PropertySection title="Image Colour" icon={Palette}>
          <PropertyCell label="Opacity" span={1} compact hint="Opacity of the image fill.">
            <NumberCell label="Opac" value={Number(fillProp('imageOpacity', 100))} min={0} max={100} step={1} defaultValue={100} onchange={(value) => set('Text.Fill.imageOpacity', value)} />
          </PropertyCell>
          <PropertyCell label="Tint" span={2} hint="Tint colour multiplied with the image fill.">
            <PropertyColor
              value={String(fillProp('imageTint', 'FFFFFFFF'))}
              onchange={(value) => setTextFillTint('Text.Fill.imageTint', value)}
              onswatchclick={() => activateInspectorColorTarget({ type: 'control', controlId: core.id, path: scopeTextPath('Text.Fill.imageTint') }, String(fillProp('imageTint', 'FFFFFFFF')))}
            />
          </PropertyCell>
          <PropertyCell label="Fill Order" span={1} compact hint="Draw order of the main text fill layer. Lower draws earlier, higher draws later.">
            <NumberCell label="Order" value={Number(fillProp('order', 50))} step={1} defaultValue={50} onchange={(value) => setFillNumber('order', value, 1)} />
          </PropertyCell>
        </PropertySection>
      {/if}
    {/if}

    {#if textFillModeValue === 'texture'}
      <PropertySection
        title="Texture"
        icon={BrickWall}
        collapsed={$sectionCollapse[fillLayerCollapseKey('texture')] ?? false}
        ontoggle={(value) => setCollapsed(fillLayerCollapseKey('texture'), value)}
      >
        <div class="bg-file-row">
          <button class="bg-browse-btn" title="Browse..." onclick={() => chooseTextFillAsset('texture')}>...</button>
          <input class="val" type="text" value={String(fillProp('textureSrc', ''))} placeholder="No texture selected" readonly />
        </div>
      </PropertySection>
      {#if !($sectionCollapse[fillLayerCollapseKey('texture')] ?? false)}
        <PropertySection title="Texture Geometry" icon={Move}>
          <PropertyCell label="Scale" span={1} compact hint="Tile scale for the texture pattern.">
            <NumberCell label="Scale" value={Number(fillProp('textureTileScale', 1))} min={0.1} step={0.1} defaultValue={1} onchange={(value) => set('Text.Fill.textureTileScale', value)} />
          </PropertyCell>
          <PropertyCell label="Offset X" span={1} compact hint="Horizontal offset of the tiled pattern.">
            <NumberCell label="X" value={Number(fillProp('textureOffsetX', 0))} step={1} defaultValue={0} onchange={(value) => set('Text.Fill.textureOffsetX', value)} />
          </PropertyCell>
          <PropertyCell label="Offset Y" span={1} compact hint="Vertical offset of the tiled pattern.">
            <NumberCell label="Y" value={Number(fillProp('textureOffsetY', 0))} step={1} defaultValue={0} onchange={(value) => set('Text.Fill.textureOffsetY', value)} />
          </PropertyCell>
        </PropertySection>

        <PropertySection title="Texture Colour" icon={Palette}>
          <PropertyCell label="Opacity" span={1} compact hint="Opacity of the texture fill.">
            <NumberCell label="Opac" value={Number(fillProp('textureOpacity', 100))} min={0} max={100} step={1} defaultValue={100} onchange={(value) => set('Text.Fill.textureOpacity', value)} />
          </PropertyCell>
          <PropertyCell label="Tint" span={2} hint="Tint colour multiplied with the texture fill.">
            <PropertyColor
              value={String(fillProp('textureTint', 'FFFFFFFF'))}
              onchange={(value) => setTextFillTint('Text.Fill.textureTint', value)}
              onswatchclick={() => activateInspectorColorTarget({ type: 'control', controlId: core.id, path: scopeTextPath('Text.Fill.textureTint') }, String(fillProp('textureTint', 'FFFFFFFF')))}
            />
          </PropertyCell>
          <PropertyCell label="Fill Order" span={1} compact hint="Draw order of the main text fill layer. Lower draws earlier, higher draws later.">
            <NumberCell label="Order" value={Number(fillProp('order', 50))} step={1} defaultValue={50} onchange={(value) => setFillNumber('order', value, 1)} />
          </PropertyCell>
        </PropertySection>
      {/if}
    {/if}</div>
      {/if}
      {#if !dock || dockGroup === 'flow'}
        <div class="text-group" class:dock-wide={dock}><PropertySection
      title="Flow"
      icon={Spline}
      collapsed={orientationSectionCollapsed}
      ontoggle={(value) => setCollapsed(sectionKey('orientation'), value)}
      tools={dock ? undefined : openFlow}
    >
      <PropertyCell label="Reading" span={4} hint="Choose the reading direction or mirror the text glyphs.">
        <div class="reading-row">
          {#each TEXT_READING_OPTIONS as option}
            <button
              class="reading-btn"
              class:active={textReadingOrientationValue === option.value}
              title={option.label}
              style={`grid-column: span ${option.span ?? 1}`}
              onclick={() => setReadingOrientation(option.value)}
            >
              <option.icon size={11} strokeWidth={1.7} />
              <span>{option.label}</span>
            </button>
          {/each}
        </div>
      </PropertyCell>

      <PropertyCell label="Mode" span={4} hint="How the text flows: as a block, on a line, stepped, or bent onto an arc or circle.">
        {#if dock}
          <select class="text-select" value={textFlowModeValue} onchange={(event) => setFlowMode(event.target.value)}>
            {#each FLOW_MODE_OPTIONS as option}<option value={option.value}>{option.label}</option>{/each}
          </select>
        {:else}
        <div class="flow-mode-grid">
          {#each FLOW_MODE_OPTIONS as option}
            <button
              class="flow-mode-btn"
              class:active={textFlowModeValue === option.value}
              onclick={() => setFlowMode(option.value)}
            >{option.label}</button>
          {/each}
        </div>
        {/if}
      </PropertyCell>

      <PropertyCell label="Distribution" span={1} hint="Natural uses measured advances, Fit stretches along the path, Justify expands spaces, Fixed uses a constant advance.">
        <select class="text-select" value={String(position?.flowDistribution ?? 'natural')} onchange={(event) => set('Text.Position.flowDistribution', event.target.value)}>
          <option value="natural">Natural</option>
          <option value="fit">Fit to Path</option>
          <option value="justify">Justify to Path</option>
          <option value="fixed">Fixed</option>
        </select>
      </PropertyCell>
      <PropertyCell label="Facing" span={1} hint="Rotate glyphs to the path, keep them upright, or turn them inward/outward.">
        <select class="text-select" value={String(position?.flowFacing ?? 'path')} onchange={(event) => set('Text.Position.flowFacing', event.target.value)}>
          <option value="path">Follow</option>
          <option value="upright">Upright</option>
          <option value="inward">Inward</option>
          <option value="outward">Outward</option>
        </select>
      </PropertyCell>
      <PropertyCell label="Side" span={1} hint="Offset the path to the inside or outside of its baseline.">
        <select class="text-select" value={String(position?.flowSide ?? 'center')} onchange={(event) => set('Text.Position.flowSide', event.target.value)}>
          <option value="center">Center</option>
          <option value="inside">Inside</option>
          <option value="outside">Outside</option>
        </select>
      </PropertyCell>
      <PropertyCell label="Reverse" span={1} hint="Reverse the path direction before distributing the text.">
        <select class="text-select" value={position?.flowReverse === true ? 'yes' : 'no'} onchange={(event) => set('Text.Position.flowReverse', event.target.value === 'yes')}>
          <option value="no">No</option>
          <option value="yes">Yes</option>
        </select>
      </PropertyCell>

      <PropertyCell label="Start Offset" span={1} compact hint="Offset the text run along the path before the first glyph is placed.">
        <NumberCell label="Start" value={Number(position?.flowStartOffset ?? 0)} step={1} defaultValue={0} onchange={(value) => set('Text.Position.flowStartOffset', value)} />
      </PropertyCell>
      <PropertyCell label="Fixed Advance" span={1} compact disabled={String(position?.flowDistribution ?? 'natural') !== 'fixed'} hint="Advance used by Fixed distribution mode.">
        <NumberCell label="Adv" value={Number(position?.flowFixedAdvance ?? 0)} min={0} step={1} defaultValue={0} onchange={(value) => set('Text.Position.flowFixedAdvance', value)} disabled={String(position?.flowDistribution ?? 'natural') !== 'fixed'} />
      </PropertyCell>

      {#if textFlowModeValue === 'rotate' || textFlowModeValue === 'line' || textFlowModeValue === 'wave' || textFlowModeValue === 'zigzag' || textFlowModeValue === 'perimeter'}
        <PropertyCell label="Angle" span={4} compact hint="Set the exact angle in degrees. Rotate turns the text block; Line distributes letters across an angled baseline.">
          <NumberCell
            label="Angle"
            value={textFlowAngleValue}
            step={1}
            onchange={setFlowAngle}
          />
        </PropertyCell>
      {/if}
      {#if textFlowModeValue === 'stair'}
        <PropertyCell label="Step X" span={1} compact hint="Horizontal shift applied to each successive character in stair mode.">
          <NumberCell
            label="Step X"
            value={position?.flowStepX ?? 8}
            step={1}
            defaultValue={8}
            onchange={(value) => set('Text.Position.flowStepX', value)}
          />
        </PropertyCell>
        <PropertyCell label="Step Y" span={1} compact hint="Vertical shift applied to each successive character in stair mode.">
          <NumberCell
            label="Step Y"
            value={position?.flowStepY ?? 8}
            step={1}
            defaultValue={8}
            onchange={(value) => set('Text.Position.flowStepY', value)}
          />
        </PropertyCell>
        <PropertyCell label="Unit" span={4} hint="Apply stair stepping per character, per word, or per explicit line.">
          <select class="text-select" value={String(position?.flowStairUnit ?? 'character')} onchange={(event) => set('Text.Position.flowStairUnit', event.target.value)}>
            <option value="character">Character</option>
            <option value="word">Word</option>
            <option value="line">Line</option>
          </select>
        </PropertyCell>
      {:else if textFlowModeValue === 'vertical'}
        <PropertyCell label="Step Y" span={1} compact hint="Vertical advance between glyphs in true vertical typesetting.">
          <NumberCell label="Step Y" value={Number(position?.flowStepY ?? 8)} step={1} defaultValue={8} onchange={(value) => set('Text.Position.flowStepY', value)} />
        </PropertyCell>
        <PropertyCell label="Step X" span={1} compact hint="Horizontal column offset between explicit lines in true vertical typesetting.">
          <NumberCell label="Step X" value={Number(position?.flowStepX ?? 8)} step={1} defaultValue={8} onchange={(value) => set('Text.Position.flowStepX', value)} />
        </PropertyCell>
      {:else if textFlowModeValue === 'arc'}
        <PropertyCell label="Angle" span={1} compact hint="Centre angle for the arc in degrees.">
          <NumberCell
            label="Angle"
            value={textFlowAngleValue}
            step={1}
            onchange={setFlowAngle}
          />
        </PropertyCell>
        <PropertyCell label="Radius" span={1} compact hint="Distance from the arc centre to the glyph baseline.">
          <NumberCell
            label="Rad"
            value={position?.flowRadius ?? 48}
            min={1}
            step={1}
            defaultValue={48}
            onchange={(value) => set('Text.Position.flowRadius', value)}
          />
        </PropertyCell>
        <PropertyCell label="Sweep" span={1} compact hint="How much of the circle the arc should cover, in degrees. Negative values reverse the direction.">
          <NumberCell
            label="Sweep"
            value={position?.flowSweep ?? 180}
            step={1}
            defaultValue={180}
            onchange={(value) => set('Text.Position.flowSweep', value)}
          />
        </PropertyCell>
      {:else if textFlowModeValue === 'circle'}
        <PropertyCell label="Angle" span={1} compact hint="Starting angle for the full-circle text run in degrees.">
          <NumberCell
            label="Angle"
            value={textFlowAngleValue}
            step={1}
            onchange={setFlowAngle}
          />
        </PropertyCell>
        <PropertyCell label="Radius" span={1} compact hint="Distance from the circle centre to the glyph baseline.">
          <NumberCell
            label="Rad"
            value={position?.flowRadius ?? 48}
            min={1}
            step={1}
            defaultValue={48}
            onchange={(value) => set('Text.Position.flowRadius', value)}
          />
        </PropertyCell>
      {:else if textFlowModeValue === 'wave' || textFlowModeValue === 'zigzag'}
        <PropertyCell label="Amplitude" span={1} compact hint="Wave or zigzag height from the baseline.">
          <NumberCell label="Amp" value={Number(position?.flowAmplitude ?? 18)} min={0} step={1} defaultValue={18} onchange={(value) => set('Text.Position.flowAmplitude', value)} />
        </PropertyCell>
        <PropertyCell label="Frequency" span={1} compact hint="How many wave or zigzag cycles the run should cover.">
          <NumberCell label="Freq" value={Number(position?.flowFrequency ?? 1)} min={0.1} step={0.1} defaultValue={1} onchange={(value) => set('Text.Position.flowFrequency', value)} />
        </PropertyCell>
      {:else if textFlowModeValue === 'spiral'}
        <PropertyCell label="Turns" span={1} compact hint="How many turns the spiral should complete.">
          <NumberCell label="Turns" value={Number(position?.flowTurns ?? 2)} min={0.1} step={0.1} defaultValue={2} onchange={(value) => set('Text.Position.flowTurns', value)} />
        </PropertyCell>
        <PropertyCell label="Radius" span={1} compact hint="Base radius of the spiral.">
          <NumberCell label="Rad" value={Number(position?.flowRadius ?? 48)} min={1} step={1} defaultValue={48} onchange={(value) => set('Text.Position.flowRadius', value)} />
        </PropertyCell>
      {:else if textFlowModeValue === 'perimeter'}
        <PropertyCell label="Inset" span={4} compact hint="Inset the text path from the component edge.">
          <NumberCell label="Inset" value={Number(position?.flowPerimeterInset ?? 0)} step={1} defaultValue={0} onchange={(value) => set('Text.Position.flowPerimeterInset', value)} />
        </PropertyCell>
      {:else if textFlowModeValue === 'bezier'}
        <PropertyCell label="Start X" span={1} compact hint="Bezier start X as a percentage of the text box.">
          <NumberCell label="St X" value={Number(position?.flowPathStartX ?? 0)} step={1} defaultValue={0} onchange={(value) => set('Text.Position.flowPathStartX', value)} />
        </PropertyCell>
        <PropertyCell label="Start Y" span={1} compact hint="Bezier start Y as a percentage of the text box.">
          <NumberCell label="St Y" value={Number(position?.flowPathStartY ?? 50)} step={1} defaultValue={50} onchange={(value) => set('Text.Position.flowPathStartY', value)} />
        </PropertyCell>
        <PropertyCell label="End X" span={1} compact hint="Bezier end X as a percentage of the text box.">
          <NumberCell label="End X" value={Number(position?.flowPathEndX ?? 100)} step={1} defaultValue={100} onchange={(value) => set('Text.Position.flowPathEndX', value)} />
        </PropertyCell>
        <PropertyCell label="End Y" span={1} compact hint="Bezier end Y as a percentage of the text box.">
          <NumberCell label="End Y" value={Number(position?.flowPathEndY ?? 50)} step={1} defaultValue={50} onchange={(value) => set('Text.Position.flowPathEndY', value)} />
        </PropertyCell>
        <PropertyCell label="Ctrl 1 X" span={1} compact hint="Bezier first control handle X.">
          <NumberCell label="C1 X" value={Number(position?.flowPathC1X ?? 33)} step={1} defaultValue={33} onchange={(value) => set('Text.Position.flowPathC1X', value)} />
        </PropertyCell>
        <PropertyCell label="Ctrl 1 Y" span={1} compact hint="Bezier first control handle Y.">
          <NumberCell label="C1 Y" value={Number(position?.flowPathC1Y ?? 0)} step={1} defaultValue={0} onchange={(value) => set('Text.Position.flowPathC1Y', value)} />
        </PropertyCell>
        <PropertyCell label="Ctrl 2 X" span={1} compact hint="Bezier second control handle X.">
          <NumberCell label="C2 X" value={Number(position?.flowPathC2X ?? 66)} step={1} defaultValue={66} onchange={(value) => set('Text.Position.flowPathC2X', value)} />
        </PropertyCell>
        <PropertyCell label="Ctrl 2 Y" span={1} compact hint="Bezier second control handle Y.">
          <NumberCell label="C2 Y" value={Number(position?.flowPathC2Y ?? 100)} step={1} defaultValue={100} onchange={(value) => set('Text.Position.flowPathC2Y', value)} />
        </PropertyCell>
      {:else if textFlowModeValue === 'polyline' || textFlowModeValue === 'freehand'}
        {#each Array.from({ length: dock ? Math.max(4, position?.[textFlowModeValue === 'freehand' ? 'flowFreehandPoints' : 'flowPolylinePoints']?.length ?? 0) : 4 }, (_, index) => index) as index}
          <PropertyCell label={`P${index + 1} X`} span={1} compact hint="Path point X as a percentage of the text box.">
            <NumberCell label={`P${index + 1} X`} value={flowPointValue(textFlowModeValue === 'freehand' ? 'flowFreehandPoints' : 'flowPolylinePoints', index, 'x', index * 33)} step={1} defaultValue={index * 33} onchange={(value) => setFlowPointValue(textFlowModeValue === 'freehand' ? 'flowFreehandPoints' : 'flowPolylinePoints', index, 'x', value)} />
          </PropertyCell>
          <PropertyCell label={`P${index + 1} Y`} span={1} compact hint="Path point Y as a percentage of the text box.">
            <NumberCell label={`P${index + 1} Y`} value={flowPointValue(textFlowModeValue === 'freehand' ? 'flowFreehandPoints' : 'flowPolylinePoints', index, 'y', 50)} step={1} defaultValue={50} onchange={(value) => setFlowPointValue(textFlowModeValue === 'freehand' ? 'flowFreehandPoints' : 'flowPolylinePoints', index, 'y', value)} />
          </PropertyCell>
        {/each}
      {/if}
      {#if dock && textFlowModeValue === 'line'}
        <PropertyCell label="Step X" compact><NumberCell label="Step X" value={position?.flowStepX ?? 8} onchange={(v) => set('Text.Position.flowStepX', v)} /></PropertyCell>
        <PropertyCell label="Step Y" compact><NumberCell label="Step Y" value={position?.flowStepY ?? 8} onchange={(v) => set('Text.Position.flowStepY', v)} /></PropertyCell>
      {/if}
      {#if dock && curvePresetsFor(textFlowModeValue).length}
        <PropertyCell label="Path presets" span={4}>
          <div class="style-row">
            {#each curvePresetsFor(textFlowModeValue) as preset}
              <button class="style-btn" onclick={() => { for (const [path, value] of Object.entries(curvePresetPatch(textFlowModeValue, preset))) set(path, value); }}>{preset.label}</button>
            {/each}
          </div>
        </PropertyCell>
      {/if}
    </PropertySection></div>
      {/if}
      {#if !dock}
        <PropertySection
      title="Effects"
      icon={Sparkles}
      collapsed={effectsSectionCollapsed}
      ontoggle={(value) => setCollapsed(sectionKey('effects'), value)}
      tools={openTextEffects}
    >
      <PropertyCell label="Effects" span={4} hint="Apply text-specific effects to glyphs instead of the whole control box.">
        <div class="effect-toggle-grid">
          <button class="style-btn" class:active={textEffects?.outlineEnabled === true} onclick={() => toggleTextEffect('outlineEnabled')}>Outline</button>
          <button class="style-btn" class:active={textEffects?.stroke2Enabled === true} onclick={() => toggleTextEffect('stroke2Enabled')}>2nd Stroke</button>
          <button class="style-btn" class:active={textEffects?.shadowEnabled === true} onclick={() => toggleTextEffect('shadowEnabled')}>Shadow</button>
          <button class="style-btn" class:active={textEffects?.glowEnabled === true} onclick={() => toggleTextEffect('glowEnabled')}>Glow</button>
          <button class="style-btn" class:active={textEffects?.innerGlowEnabled === true} onclick={() => toggleTextEffect('innerGlowEnabled')}>Inner Glow</button>
          <button class="style-btn" class:active={textEffects?.innerShadowEnabled === true} onclick={() => toggleTextEffect('innerShadowEnabled')}>Inner Shadow</button>
          <button class="style-btn" class:active={textEffects?.bevelEnabled === true} onclick={() => toggleTextEffect('bevelEnabled')}>Bevel</button>
          <button class="style-btn" class:active={textEffects?.blurEnabled === true} onclick={() => toggleTextEffect('blurEnabled')}>Blur</button>
          <button class="style-btn" class:active={textEffects?.motionEnabled === true} onclick={() => toggleTextEffect('motionEnabled')}>Motion</button>
          <button class="style-btn" class:active={reflectionEffectActive} onclick={toggleReflectionEffect}>Reflection</button>
          <button class="style-btn" class:active={textEffects?.knockout === true} onclick={() => toggleTextEffect('knockout')}>Hollow</button>
        </div>
      </PropertyCell>

      <PropertyCell label="" span={4} compact
        hint="Thickness, distance, colour, dash, order and the rest — with a live specimen beside them.">
        <p class="effects-moved">
          Switch an effect on here; its settings are in <b>Text → Effects</b> in the display dock.
        </p>
      </PropertyCell>
    </PropertySection>
      {:else if dockGroup === 'effects'}
        <TextDockEffects bind:selected={dockEffect} values={textEffects} controlId={core?.id ?? ''} onset={(key, value) => set('Text.Effects.' + key, value)} />
      {/if}
      {#if !dock || dockGroup === 'lines'}
        <div class="text-group" class:dock-wide={dock}><PropertySection
      title="Line"
      icon={Minus}
      collapsed={lineSectionCollapsed}
      ontoggle={(value) => setCollapsed(sectionKey('line'), value)}
    >
      <PropertyCell label="Type" span={4} hint="Toggle underline, strikethrough, and overline decorations.">
        <div class="style-row">
          <button class="style-btn" class:active={font?.underline === true} title="Underline" onclick={toggleUnderline}>
            <Underline size={14} strokeWidth={1.8} />
          </button>
          <button class="style-btn" class:active={font?.strikethrough === true} title="Strikethrough" onclick={toggleStrikethrough}>
            <Strikethrough size={14} strokeWidth={1.8} />
          </button>
          <button class="style-btn" class:active={font?.overline === true} title="Overline" onclick={toggleOverline}>
            <span class="overline-mark">O</span>
          </button>
        </div>
      </PropertyCell>


      {#if dock}
        <PropertyCell label="Edit line" span={4} hint="Each decoration keeps its own settings, whether enabled or disabled.">
          <div class="style-row">
            {#each ['underline', 'strikethrough', 'overline'] as kind}
              <button class="style-btn" class:active={dockLine === kind} aria-pressed={dockLine === kind} onclick={() => { dockLine = kind; }}>{kind}</button>
            {/each}
          </div>
        </PropertyCell>
      {/if}
      {#if dock ? dockLine === 'underline' : font?.underline === true}
        <TextLineDecorationControls
          title="Underline"
          yLabel="Underline Y"
          thicknessLabel="Underline Thickness"
          colorLabel="Underline Color"
          leftLabel="Underline Left"
          rightLabel="Underline Right"
          colorValue={String(lineProp('underlineColour', lineColourFallback))}
          displayedY={displayedLineY('underline')}
          thickness={lineProp('underlineThickness', 1)}
          displayedLeft={displayedLineLeft('underlineInsetLeft')}
          displayedRight={displayedLineRight('underlineInsetRight')}
          gap={lineProp('underlineGap', 0)}
          layerValue={lineLayerValue('underline')}
          onChangeY={(value) => setDisplayedLineY('underline', value)}
          onChangeThickness={(value) => setLineNumber('underlineThickness', value)}
          onChangeColor={(value) => setLineColor('underlineColour', value)}
          onColorSwatch={() => handleLineColorSwatch('underlineColour')}
          onChangeLeft={(value) => setDisplayedLineLeft('underlineInsetLeft', value)}
          onFitLeft={() => fitLineToLeftBorder('underline')}
          onFitWord={() => fitLineToWordWidth('underline')}
          onFitRight={() => fitLineToRightBorder('underline')}
          onChangeRight={(value) => setDisplayedLineRight('underlineInsetRight', value)}
          onSetLayer={(value) => setLineLayer('underline', value)}
          onChangeGap={(value) => setLineNumber('underlineGap', value)}
        />
      {/if}

      {#if dock ? dockLine === 'strikethrough' : font?.strikethrough === true}
        <TextLineDecorationControls
          title="Strikethrough"
          yLabel="Strike Y"
          thicknessLabel="Strike Thickness"
          colorLabel="Strike Color"
          leftLabel="Strike Left"
          rightLabel="Strike Right"
          colorValue={String(lineProp('strikethroughColour', lineColourFallback))}
          displayedY={displayedLineY('strikethrough')}
          thickness={lineProp('strikethroughThickness', 1)}
          displayedLeft={displayedLineLeft('strikethroughInsetLeft')}
          displayedRight={displayedLineRight('strikethroughInsetRight')}
          gap={lineProp('strikethroughGap', 0)}
          layerValue={lineLayerValue('strikethrough')}
          onChangeY={(value) => setDisplayedLineY('strikethrough', value)}
          onChangeThickness={(value) => setLineNumber('strikethroughThickness', value)}
          onChangeColor={(value) => setLineColor('strikethroughColour', value)}
          onColorSwatch={() => handleLineColorSwatch('strikethroughColour')}
          onChangeLeft={(value) => setDisplayedLineLeft('strikethroughInsetLeft', value)}
          onFitLeft={() => fitLineToLeftBorder('strikethrough')}
          onFitWord={() => fitLineToWordWidth('strikethrough')}
          onFitRight={() => fitLineToRightBorder('strikethrough')}
          onChangeRight={(value) => setDisplayedLineRight('strikethroughInsetRight', value)}
          onSetLayer={(value) => setLineLayer('strikethrough', value)}
          onChangeGap={(value) => setLineNumber('strikethroughGap', value)}
        />
      {/if}

      {#if dock ? dockLine === 'overline' : font?.overline === true}
        <TextLineDecorationControls
          title="Overline"
          yLabel="Overline Y"
          thicknessLabel="Overline Thickness"
          colorLabel="Overline Color"
          leftLabel="Overline Left"
          rightLabel="Overline Right"
          colorValue={String(lineProp('overlineColour', lineColourFallback))}
          displayedY={displayedLineY('overline')}
          thickness={lineProp('overlineThickness', 1)}
          displayedLeft={displayedLineLeft('overlineInsetLeft')}
          displayedRight={displayedLineRight('overlineInsetRight')}
          gap={lineProp('overlineGap', 0)}
          layerValue={lineLayerValue('overline')}
          onChangeY={(value) => setDisplayedLineY('overline', value)}
          onChangeThickness={(value) => setLineNumber('overlineThickness', value)}
          onChangeColor={(value) => setLineColor('overlineColour', value)}
          onColorSwatch={() => handleLineColorSwatch('overlineColour')}
          onChangeLeft={(value) => setDisplayedLineLeft('overlineInsetLeft', value)}
          onFitLeft={() => fitLineToLeftBorder('overline')}
          onFitWord={() => fitLineToWordWidth('overline')}
          onFitRight={() => fitLineToRightBorder('overline')}
          onChangeRight={(value) => setDisplayedLineRight('overlineInsetRight', value)}
          onSetLayer={(value) => setLineLayer('overline', value)}
          onChangeGap={(value) => setLineNumber('overlineGap', value)}
        />
      {/if}
    </PropertySection></div>
      {/if}
    </div>
  </div>
{/if}

<style>

  .text-fields, .text-group { display: contents; }
  .dock-editor { height: 100%; min-height: 0; container: text-dock / inline-size; }
  .dock-basics { display: grid; grid-template-columns: minmax(140px, 1fr) minmax(0, 3fr); flex: 0 0 auto; }
  .dock-content, .dock-font { min-width: 0; }
  .dock-basics :global(.property-section-header) { display: none; }
  .dock-basics :global(.property-grid) { padding-top: 8px; }
  .dock-font :global(.property-grid) { grid-template-columns: repeat(9, minmax(0, 1fr)); }
  .dock-basics .text-input { height: 26px; padding: 4px 6px; }
  .dock-basics .text-accept-btn { min-width: 28px; }
  .dock-editor .effect-toggle-grid { grid-template-columns: repeat(6, minmax(0, 1fr)); }
  .dock-tabs { display: flex; flex-wrap: wrap; gap: 2px; padding: 4px 8px 0; border-bottom: 1px solid #333; flex: 0 0 auto; }
  .dock-tabs button { padding: 5px 12px; border: 1px solid transparent; border-bottom: 2px solid transparent; border-radius: 3px 3px 0 0; background: #1A1A1A; color: #999; font: inherit; font-size: 11px; text-transform: capitalize; cursor: pointer; }
  .dock-tabs button.active { background: #094771; border-bottom-color: #5B9BD5; color: #FFF; }
  .dock-tabs button:hover { color: #FFF; }
  .dock-fields { display: block; flex: 1; min-height: 0; overflow: auto; }
  .dock-group { display: grid; grid-template-columns: repeat(auto-fit, minmax(min(270px, 100%), 1fr)); align-items: start; }
  .dock-wide { display: block; }
  .dock-wide :global(.property-grid) { grid-template-columns: repeat(8, minmax(0, 1fr)); }
  @container text-dock (max-width: 700px) {
    .dock-basics { grid-template-columns: 1fr; }
    .dock-font :global(.property-grid) { grid-template-columns: repeat(9, minmax(0, 1fr)); }
    .dock-wide :global(.property-grid) { grid-template-columns: repeat(4, minmax(0, 1fr)); }
    .dock-editor .effect-toggle-grid { grid-template-columns: repeat(3, minmax(0, 1fr)); }
  }
  @container text-dock (max-width: 420px) {
    .dock-font :global(.property-grid) { grid-template-columns: repeat(4, minmax(0, 1fr)); }
  }

  .text-editor-sections {
    display: flex;
    flex-direction: column;
  }


  .val { box-sizing: border-box; width: 100%; min-width: 0; height: var(--pp-field-height, 26px); padding: var(--pp-field-padding, 0 6px); background: var(--pp-field-bg, #1A1A1A); border: 1px solid var(--pp-field-border, #333); border-radius: var(--pp-field-radius, 3px); color: var(--pp-field-fg, #DDD); font-size: var(--pp-field-font, 11px); font-family: inherit; outline: none; }

  .val:focus {
    border-color: var(--pp-field-focus, #5B9BD5);
  }

  .color-input,
  .asset-row {
    display: flex;
    align-items: center;
    gap: 6px;
    flex: 1;
    min-width: 0;
  }

  .mini-swatch,
  .bg-swatch {
    border-radius: 3px;
    border: 1px solid #555;
    cursor: pointer;
    padding: 0;
  }

  .mini-swatch {
    width: 18px;
    height: 18px;
    flex-shrink: 0;
  }

  .bg-swatch {
    width: 100%;
    height: 26px;
  }

  .mini-swatch:hover,
  .bg-swatch:hover {
    border-color: #5B9BD5;
  }

  .action-btn {
    height: 26px;
    padding: 0 10px;
    border-radius: 3px;
    border: 1px solid #333;
    background: #252525;
    color: #DDD;
    font-size: 11px;
    font-family: inherit;
    cursor: pointer;
    flex-shrink: 0;
  }

  .action-btn:hover {
    border-color: #5B9BD5;
  }

  .hint-text {
    color: #555;
    font-size: 10px;
    font-style: italic;
  }

  .bg-layer-buttons {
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
    color: #777;
    border-radius: 3px;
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

  .bg-file-row {
    grid-column: span 4;
    display: flex;
    gap: 4px;
    align-items: center;
  }

  .bg-browse-btn {
    width: 36px;
    flex-shrink: 0;
    height: 26px;
    background: #252525;
    border: 1px solid #333;
    color: #888;
    font-size: 11px;
    border-radius: 3px;
    cursor: pointer;
    font-family: inherit;
  }

  .bg-browse-btn:hover {
    border-color: #5B9BD5;
    color: #DDD;
  }

  .text-input {
    width: 100%;
    min-height: 26px;
    resize: vertical;
    color: #DDD;
    font-size: 11px;
    background: #1A1A1A;
    padding: 6px 8px;
    border-radius: 3px;
    border: 1px solid #333;
    font-family: inherit;
    outline: none;
    line-height: 1.25;
  }

  .text-input:focus,
  .text-select:focus {
    border-color: #5B9BD5;
  }

  .text-select {
    width: 100%;
    height: 26px;
    color: #DDD;
    font-size: 11px;
    background: #1A1A1A;
    padding: 0 6px;
    border-radius: 3px;
    border: 1px solid #333;
    font-family: inherit;
    outline: none;
  }

    .style-row {
      display: flex;
      gap: 4px;
    }

    .shows-row {
      width: 100%;
      display: grid;
      grid-template-columns: minmax(0, 1fr) minmax(0, 1fr);
      gap: 6px;
    }

    .attached-row {
      width: 100%;
      display: flex;
      align-items: center;
      gap: 8px;
    }

    .attached-name {
      font-size: 12px;
      color: var(--pp-field-fg, #DDD);
    }

    .attached-note {
      flex: 1;
      font-size: 11px;
      color: #8b96a3;
    }

    .text-edit-row {
      width: 100%;
      display: grid;
      grid-template-columns: minmax(0, 1fr) auto;
      gap: 6px;
      align-items: stretch;
    }

    .text-accept-btn {
      min-width: 56px;
      padding: 0 12px;
      flex: 0 0 auto;
    }

    .style-btn {
      width: auto;
      height: 26px;
    display: flex;
    align-items: center;
    justify-content: center;
    background: #1A1A1A;
    border: 1px solid #333;
    color: #AAA;
    border-radius: 3px;
    cursor: pointer;
    padding: 0;
    flex: 1 1 0;
    min-width: 0;
  }

  .style-btn:hover {
    border-color: #5B9BD5;
    color: #FFF;
  }

  .style-btn.active {
    background: #094771;
    border-color: #0B6EB5;
    color: #FFF;
  }

  .offset-panel {
    display: flex;
    flex-direction: column;
    gap: 4px;
    width: 100%;
  }

  .position-picker-wrap {
    width: 100%;
    height: 80px;
    display: flex;
  }

  .flow-mode-grid {
    width: 100%;
    display: grid;
    grid-template-columns: repeat(4, minmax(0, 1fr));
    gap: 4px;
  }

  .effects-moved {
    margin: 0;
    font: 400 10.5px/1.5 'IBM Plex Sans', system-ui, sans-serif;
    color: #8a8a94;
  }
  .effects-moved b { color: #8FEDE3; font-weight: 600; }

  .effect-toggle-grid {
    width: 100%;
    display: grid;
    grid-template-columns: repeat(4, minmax(0, 1fr));
    gap: 4px;
  }

  .feature-note {
    width: 100%;
    min-height: 28px;
    display: flex;
    align-items: center;
    color: #777;
    font-size: 11px;
  }

  .flow-mode-btn {
    height: 28px;
    display: inline-flex;
    align-items: center;
    justify-content: center;
    background: #1A1A1A;
    border: 1px solid #333;
    color: #AAA;
    border-radius: 3px;
    cursor: pointer;
    padding: 0 6px;
    font-size: 10px;
    font-family: inherit;
    line-height: 1;
  }

  .flow-mode-btn:hover {
    border-color: #5B9BD5;
    color: #FFF;
  }

  .flow-mode-btn.active {
    background: #094771;
    border-color: #0B6EB5;
    color: #FFF;
  }

  .reading-row {
    width: 100%;
    display: grid;
    grid-template-columns: repeat(4, minmax(0, 1fr));
    gap: 4px;
    margin-bottom: 6px;
  }

  .reading-btn {
    height: 28px;
    display: inline-flex;
    align-items: center;
    justify-content: center;
    gap: 6px;
    background: #1A1A1A;
    border: 1px solid #333;
    color: #AAA;
    border-radius: 3px;
    cursor: pointer;
    padding: 0 10px;
    font-size: 10px;
    line-height: 1;
    font-family: inherit;
  }

  .reading-btn:hover {
    border-color: #5B9BD5;
    color: #FFF;
  }

  .reading-btn.active {
    background: #094771;
    border-color: #0B6EB5;
    color: #FFF;
  }

  .offset-row {
    display: flex;
    align-items: center;
    gap: 6px;
  }

  .offset-label {
    width: 10px;
    flex: 0 0 10px;
    color: #777;
    font-size: 10px;
    text-align: center;
    user-select: none;
  }

  .reset-btn {
    height: 24px;
    background: #1A1A1A;
    border: 1px solid #333;
    color: #BBB;
    border-radius: 3px;
    cursor: pointer;
    font-size: 10px;
    font-family: inherit;
    padding: 0 8px;
  }

  .reset-btn:hover {
    border-color: #5B9BD5;
    color: #FFF;
  }

  .reset-btn:active {
    background: #094771;
    border-color: #0B6EB5;
  }

  .overline-mark {
    font-size: 12px;
    line-height: 1;
    text-decoration: overline;
    text-decoration-thickness: 1px;
  }
  /* A colour that follows the panel's control set names its token here. Phase 1 of
     docs/design/control-sets.md: the link is shown; override is typing a colour. */
  .token-chip {
    display: inline-block;
    max-width: 100%;
    margin-top: 3px;
    padding: 0 5px;
    border-radius: 3px;
    font-size: 9.5px;
    line-height: 14px;
    font-family: ui-monospace, "Cascadia Mono", Consolas, monospace;
    color: #9fd0ff;
    background: rgba(91, 155, 213, 0.16);
    border: 1px solid rgba(91, 155, 213, 0.35);
    white-space: nowrap;
    overflow: hidden;
    text-overflow: ellipsis;
    cursor: help;
  }
</style>
