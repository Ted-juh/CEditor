<script>
  import { controlSources } from '../utils/controlSources.js';
  import { getSection, inspectorStateNameForPath, updateInspectorControlProperty as updateControlProperty } from '../stores/controls.js';
  import { activePanel } from '../stores/panels.js';
  import { LCD_PALETTES } from '../editor/LcdDisplayRenderer.svelte';
  import { lcdDesignLayoutIds, setLcdDesignLayout } from '../stores/lcdDesignLayout.js';
  import { pixelElementSelection, pixelSelectionKey, pixelElementId, selectPixelElement } from '../stores/pixelElementSelection.js';
  import { PIXEL_TEXT_KINDS, PIXEL_BAR_KINDS, PIXEL_ELEMENT_KINDS } from '../utils/pixelElements.js';
  import PropertyCell from '../properties/PropertyCell.svelte';
  import PropertySection from '../properties/PropertySection.svelte';
  import PropertyToggle from '../properties/PropertyToggle.svelte';
  import NumberCell from '../properties/NumberCell.svelte';
  import PropertyScrub from '../properties/PropertyScrub.svelte';
  import FlagStrip from '../properties/FlagStrip.svelte';
  import Segmented from '../properties/Segmented.svelte';
  import SwatchCluster from '../properties/SwatchCluster.svelte';
  import OpenInDock from '../properties/OpenInDock.svelte';
  import Grip from 'lucide-svelte/icons/grip';
  import Palette from 'lucide-svelte/icons/palette';
  import Ghost from 'lucide-svelte/icons/ghost';
  import Grid3x3 from 'lucide-svelte/icons/grid-3x3';
  import ScanLine from 'lucide-svelte/icons/scan-line';
  import Sparkles from 'lucide-svelte/icons/sparkles';
  import Monitor from 'lucide-svelte/icons/monitor';
  import LayoutGrid from 'lucide-svelte/icons/layout-grid';
  import Files from 'lucide-svelte/icons/files';
  import Shapes from 'lucide-svelte/icons/shapes';
  import Film from 'lucide-svelte/icons/film';
  import Lamp from 'lucide-svelte/icons/lamp';
  import Pencil from 'lucide-svelte/icons/pencil';
  import Type from 'lucide-svelte/icons/type';
  import { isActiveSource, activeFilterOf } from '../utils/lcdZones.js';
  import { ICON_GLYPHS, withPixelCustomFontSource } from '../utils/pixelFont.js';
  import { SECTION_DEFAULTS } from '../models/sectionDefaults.js';
  import {
    PIXEL_POWER_EFFECTS, PIXEL_POWER_LABELS, PIXEL_CHANGE_EFFECTS, PIXEL_CHANGE_LABELS, PIXEL_PAGE_EFFECTS, PIXEL_PAGE_LABELS,
    PIXEL_ENTRY_EFFECTS, PIXEL_ENTRY_LABELS, PIXEL_TEST_SIGNALS, PIXEL_TEST_SIGNAL_LABELS,
  } from '../utils/pixelEffects.js';
  const ICON_NAMES = Object.keys(ICON_GLYPHS);
  // Reset only appearance (never content: elements/layouts/text/sources).
  const APPEARANCE_KEYS = ['litColour', 'unlitColour', 'screenColour', 'backlightColour', 'glassTint',
    'backlightOn', 'brightness', 'contrast', 'gamma', 'glow', 'showGhost', 'showGlass', 'showScanlines', 'dotShape', 'padding'];
  function resetAppearance() {
    const d = SECTION_DEFAULTS.Pixel ?? {};
    for (const k of APPEARANCE_KEYS) if (k in d) set(k, d[k]);
  }

  // Element kinds: text-ish (drawn at x,y with font height h) and pixel widgets
  // (fill the x,y,w,h rect). Mirrors the LCD zone kinds minus char-only ones.
  const TEXT_KINDS = PIXEL_TEXT_KINDS;
  const WIDGET_KINDS = PIXEL_BAR_KINDS;
  // 'anim' is a placeable animation (GIF/sprite/preset) inside its own rect —
  // part of the layout, so switching layouts switches animations.
  // 'wave' = synthesized waveform driven by MIDI values (shape + cutoff/reso/
  // LFO/freq sources); 'scope' = rolling history trace of the bound source.
  const ELEMENT_KINDS = PIXEL_ELEMENT_KINDS;   // ce.components.pixel.kind takes the same list
  const PAINT_MAX = 576; // cap the on-screen paint grid (24×24) to keep the DOM light

  let { control = null, dockGroup = '' } = $props();

  let core = $derived(getSection(control, 'Core'));
  let pixel = $derived(getSection(control, 'Pixel'));
  let paletteEntries = $derived(Object.entries(LCD_PALETTES));

  // Any control on the panel (for element linking).
  let allSources = $derived(
    controlSources($activePanel?.controls, 'any', core?.id)
  );

  // Range-valued controls (for the brightness source).
  let valueSources = $derived(
    controlSources($activePanel?.controls, 'range', core?.id)
  );

  function set(prop, value, stateName = undefined) {
    if (!core?.id) return;
    updateControlProperty(core.id, `Pixel.${prop}`, value, stateName);
  }

  function toggle(prop, defaultOn = true) {
    const current = pixel?.[prop];
    const isOn = current === undefined ? defaultOn : current !== false;
    set(prop, !isOn);
  }

  function applyPalette(id) {
    const p = LCD_PALETTES[id];
    if (!p) return;
    set('palette', id);
    set('litColour', p.lit);
    set('unlitColour', p.unlit);
    set('screenColour', p.screen);
    set('backlightColour', p.backlight);
  }

  function onPickImage(event) {
    const file = event?.target?.files?.[0];
    if (!file || !core?.id) return;
    const targetId = core.id;
    const targetState = inspectorStateNameForPath('Pixel.imageSrc');
    const reader = new FileReader();
    reader.onload = () => {
      if (core?.id !== targetId) return;
      updateControlProperty(targetId, 'Pixel.imageSrc', String(reader.result ?? ''), targetState);
    };
    reader.readAsDataURL(file);
  }

  function onPickAnim(event) {
    const file = event?.target?.files?.[0];
    if (!file || !core?.id) return;
    const targetId = core.id;
    const targetState = inspectorStateNameForPath('Pixel.animSrc');
    const reader = new FileReader();
    reader.onload = () => {
      if (core?.id !== targetId) return;
      if (file.type === 'image/gif') updateControlProperty(targetId, 'Pixel.animFrames', 0, targetState);
      updateControlProperty(targetId, 'Pixel.animSrc', String(reader.result ?? ''), targetState);
    };
    reader.readAsDataURL(file);
  }

  // Custom bitmap font: import a glyph sheet, or tweak its cell metrics.
  function setCustomFont(patch) {
    const cur = pixel?.customFont ?? { glyphW: 6, glyphH: 8, cols: 16, first: 32, src: '' };
    set('customFont', { ...cur, ...patch });
  }
  function onPickCustomFont(event) {
    const file = event?.target?.files?.[0];
    if (!file || !core?.id) return;
    const targetId = core.id;
    const targetState = inspectorStateNameForPath('Pixel.customFont');
    const reader = new FileReader();
    reader.onload = () => {
      if (core?.id !== targetId) return;
      updateControlProperty(
        targetId,
        'Pixel.customFont',
        withPixelCustomFontSource(pixel?.customFont, reader.result),
        targetState,
      );
    };
    reader.readAsDataURL(file);
  }

  function onPickElementAnim(i, event) {
    const file = event?.target?.files?.[0];
    if (!file || !core?.id || !elements[i]) return;
    const targetId = core.id;
    const targetLayoutId = selectionLayout;
    const targetElementId = pixelElementId(elements[i], i);
    const targetState = inspectorStateNameForPath('Pixel.elements');
    const reader = new FileReader();
    reader.onload = () => {
      if (core?.id !== targetId || selectionLayout !== targetLayoutId) return;
      const next = cloneElements();
      if (next[i] && pixelElementId(next[i], i) === targetElementId) {
        next[i].animSrc = String(reader.result ?? '');
        next[i].animMode = 'file';
        if (file.type === 'image/gif') next[i].animFrames = 0;
        commitElements(next, targetState);
      }
    };
    reader.readAsDataURL(file);
  }

  // --- Layouts / pages (same engine as the LCD) ---
  let layouts = $derived(Array.isArray(pixel?.layouts) ? pixel.layouts : []);
  let editLayoutId = $derived($lcdDesignLayoutIds[core?.id] ?? '');
  let editLayout = $derived(layouts.find((l) => String(l?.id) === String(editLayoutId)) ?? layouts[0] ?? null);
  // A layout as the lists show it: its number, which is how a script addresses it, and its name.
  function layoutLabel(layout, index) {
    return `${index + 1} · ${layout?.name || layout?.id || ''}`;
  }
  let pages = $derived(pixel?.pages ?? {});
  let pixelsW = $derived(Math.max(8, Math.round(Number(pixel?.pixelsW ?? 128))));
  let pixelsH = $derived(Math.max(8, Math.round(Number(pixel?.pixelsH ?? 64))));

  function genId(prefix) {
    return `${prefix}${Math.random().toString(36).slice(2, 8)}${Date.now().toString(36).slice(-3)}`;
  }
  function cloneLayouts() { return $state.snapshot(layouts); }
  function commitLayouts(next) { set('layouts', next); }
  function clonePages() { return $state.snapshot(pages ?? {}); }
  function commitPages(next) { set('pages', next); }
  function setPageProp(prop, value) { const p = clonePages(); p[prop] = value; commitPages(p); }

  function selectEditLayout(id) {
    setLcdDesignLayout(core?.id, id);
  }
  function addLayout() {
    const next = cloneLayouts();
    const id = genId('lay_');
    // The first layout adopts the current flat elements so nothing is lost.
    next.push({ id, name: `Layout ${next.length + 1}`, elements: next.length === 0 ? $state.snapshot(flatElements) : [] });
    commitLayouts(next);
    setLcdDesignLayout(core?.id, id);
    if (next.length === 1) {
      const p = clonePages();
      p.defaultLayoutId = id;
      commitPages(p);
    }
  }
  function removeLayout(id) {
    commitLayouts(cloneLayouts().filter((l) => String(l.id) !== String(id)));
  }
  function duplicateLayout(id) {
    const next = cloneLayouts();
    const src = next.find((x) => String(x.id) === String(id));
    if (!src) return;
    const copy = $state.snapshot(src);
    copy.id = genId('lay_');
    copy.name = `${src.name ?? 'Layout'} copy`;
    for (const el of (Array.isArray(copy.elements) ? copy.elements : [])) el.id = genId('el_');
    next.splice(next.indexOf(src) + 1, 0, copy);
    commitLayouts(next);
    setLcdDesignLayout(core?.id, copy.id);
  }
  function renameLayout(id, name) {
    const next = cloneLayouts();
    const l = next.find((x) => String(x.id) === String(id));
    if (l) { l.name = String(name ?? ''); commitLayouts(next); }
  }
  function addSelectorRow() {
    const p = clonePages();
    p.selectorMap = Array.isArray(p.selectorMap) ? p.selectorMap : [];
    p.selectorMap.push({ when: '', layoutId: editLayout?.id ?? '' });
    commitPages(p);
  }
  function setSelectorRow(i, prop, value) {
    const p = clonePages();
    if (Array.isArray(p.selectorMap) && p.selectorMap[i]) { p.selectorMap[i][prop] = value; commitPages(p); }
  }
  function moveSelectorRow(i, delta) {
    const p = clonePages();
    const list = p.selectorMap ?? [];
    const target = i + delta;
    if (target < 0 || target >= list.length) return;
    [list[i], list[target]] = [list[target], list[i]];
    commitPages(p);
  }
  function removeSelectorRow(i) {
    const p = clonePages();
    if (Array.isArray(p.selectorMap)) { p.selectorMap.splice(i, 1); commitPages(p); }
  }
  function addOverlay() {
    const p = clonePages();
    p.overlays = Array.isArray(p.overlays) ? p.overlays : [];
    p.overlays.push({ id: genId('ov_'), layoutId: editLayout?.id ?? '', sourceId: '', duration: 800, dismiss: 'timer' });
    commitPages(p);
  }
  function setOverlay(i, prop, value) {
    const p = clonePages();
    if (Array.isArray(p.overlays) && p.overlays[i]) { p.overlays[i][prop] = value; commitPages(p); }
  }
  function removeOverlay(i) {
    const p = clonePages();
    if (Array.isArray(p.overlays)) { p.overlays.splice(i, 1); commitPages(p); }
  }

  // Known values of the Pages selector control (pick-list for "When").
  let selectorOptions = $derived.by(() => {
    const src = ($activePanel?.controls ?? [])
      .find((c) => String(c?._children?.Core?.id ?? '') === String(pages?.selectorSourceId ?? ''));
    if (!src) return null;
    const b = src._children?.Behavior ?? {};
    const bt = String(b.buttonType ?? '').trim().toLowerCase();
    if (bt === 'combobox' || bt === 'radio' || bt === 'cyclic') {
      const rows = Array.isArray(src._children?.Value?.rows) ? src._children.Value.rows : [];
      const opts = rows.filter((r) => r?.enabled !== false)
        .map((r) => ({ value: String(r.internalValue ?? r.id ?? ''), label: String(r.displayText ?? r.internalValue ?? r.id ?? '') }));
      if (opts.length) return opts;
    }
    if (String(b.family ?? '') === 'select' || String(b.valueType ?? '') === 'bool' || String(b.family ?? '') === 'trigger') {
      return [{ value: '0', label: '0 (Off)' }, { value: '1', label: '1 (On)' }];
    }
    return null;
  });

  // --- Elements (of the edited layout, or the flat list when no layouts) ---
  let flatElements = $derived(Array.isArray(pixel?.elements) ? pixel.elements : []);
  let elements = $derived(layouts.length ? (Array.isArray(editLayout?.elements) ? editLayout.elements : []) : flatElements);
  let selectionLayout = $derived(layouts.length ? String(editLayout?.id ?? '') : '');
  let selectedElementId = $derived($pixelElementSelection.get(pixelSelectionKey(core?.id, selectionLayout)));
  function selectElement(i) {
    if (elements[i]) selectPixelElement(core?.id, selectionLayout, pixelElementId(elements[i], i));
  }

  function cloneElements() { return $state.snapshot(elements); }
  function commitElements(next, stateName = undefined) {
    if (!layouts.length) { set('elements', next, stateName); return; }
    const all = cloneLayouts();
    const l = all.find((x) => String(x.id) === String(editLayout?.id));
    if (!l) return;
    l.elements = next;
    set('layouts', all, stateName);
  }

  function addElement() {
    const next = cloneElements();
    next.push({
      id: genId('el_'), name: '', kind: 'vbar', x: 4, y: 4,
      w: 12, h: Math.max(8, pixelsH - 8),
      sourceId: '', align: 'left', precision: 0, prefix: '', suffix: '', label: '',
      frame: false, ticks: false, peakHold: false, smooth: false, visible: true,
    });
    commitElements(next);
    selectPixelElement(core?.id, selectionLayout, pixelElementId(next[next.length - 1], next.length - 1));
  }
  function removeElement(i) {
    const next = cloneElements();
    next.splice(i, 1);
    commitElements(next);
    const index = Math.min(i, next.length - 1);
    selectPixelElement(core?.id, selectionLayout, index >= 0 ? pixelElementId(next[index], index) : null);
  }
  function duplicateElement(i) {
    const next = cloneElements();
    const src = next[i];
    if (!src) return;
    const copy = $state.snapshot(src);
    copy.id = genId('el_');
    // The copy is a DIFFERENT element — that is what the nudge below says — so it does not inherit
    // the script name. (Duplicating a LAYOUT does keep the names, and should: those are the same
    // elements on another page.) Two elements answering to one name are written together, which is
    // right for a page copy and wrong for a second widget beside the first.
    copy.name = '';
    // Nudge the copy so it doesn't sit exactly on the original.
    copy.x = Math.min(pixelsW - 1, (Number(copy.x) || 0) + 2);
    copy.y = Math.min(pixelsH - 1, (Number(copy.y) || 0) + 2);
    next.splice(i + 1, 0, copy);
    commitElements(next);
    selectPixelElement(core?.id, selectionLayout, pixelElementId(copy, i + 1));
  }
  function setElement(i, prop, value) {
    const next = cloneElements();
    if (next[i]) { next[i][prop] = value; commitElements(next); }
  }
  // Distinct non-empty group names in the active element set.
  let groupNames = $derived([...new Set(elements
    .map((e) => String(e?.group ?? '').trim())
    .filter(Boolean))]);
  // Is every member of a group currently visible?
  function groupVisible(name) {
    return elements.filter((e) => String(e?.group ?? '').trim() === name).every((e) => e?.visible !== false);
  }
  // Show/hide all members of a group at once.
  function setGroupVisible(name, visible) {
    const next = cloneElements();
    for (const e of next) if (String(e?.group ?? '').trim() === name) e.visible = visible;
    commitElements(next);
  }
  // The Source dropdown value: any "@active#kind" collapses to "@active".
  function elementSourceValue(el) { return isActiveSource(el?.sourceId) ? '@active' : (el?.sourceId ?? ''); }
  // Set the "@active" kind filter (''=any) by rewriting the compound source id.
  function setElementActiveKind(i, kind) { setElement(i, 'sourceId', kind ? `@active#${kind}` : '@active'); }
  // Freehand bitmap paint: toggle the bit at (x,y) within the element's w×h grid.
  function bitmapDims(el) {
    return { w: Math.max(1, Math.round(Number(el?.w) || 8)), h: Math.max(1, Math.round(Number(el?.h) || 8)) };
  }
  function paintBits(el) {
    const { w, h } = bitmapDims(el);
    return String(el?.bits ?? '').padEnd(w * h, '0').slice(0, w * h);
  }
  function togglePaintBit(i, el, idx) {
    const arr = paintBits(el).split('');
    arr[idx] = arr[idx] === '1' ? '0' : '1';
    setElement(i, 'bits', arr.join(''));
  }
  function clearPaint(i) { setElement(i, 'bits', ''); }
  function invertPaint(i, el) {
    const arr = paintBits(el).split('').map((c) => (c === '1' ? '0' : '1'));
    setElement(i, 'bits', arr.join(''));
  }
  function moveElement(i, dir) {
    const next = cloneElements();
    const j = i + dir;
    if (j < 0 || j >= next.length) return;
    const [moved] = next.splice(i, 1);
    next.splice(j, 0, moved);
    commitElements(next);
  }
  let expandedElementId = $state('');
  function toggleElementExtras(key) { expandedElementId = expandedElementId === key ? '' : key; }

  // Which controls count as "@active" (empty = any control).
  let activeScope = $derived(Array.isArray(pixel?.activeScope) ? pixel.activeScope : []);
  function addScope() { set('activeScope', [...activeScope, '']); }
  function setScope(i, id) { const next = [...activeScope]; next[i] = id; set('activeScope', next); }
  function removeScope(i) { const next = [...activeScope]; next.splice(i, 1); set('activeScope', next); }
</script>

<!--
  The way into the dock tab that covers this editor, in PropertySection's `tools` slot.
  Until this button existed the tab could not be reached from the properties panel at all —
  you had to find it in the dock strip yourself and press "Use selection".
  utils/dockOpeners.js has the reasoning and the registry.
-->
{#snippet openLightingTab()}
  <OpenInDock tab="effects" controlId={core?.id ?? ''} domain="lighting" what="this screen's lighting" compact />
{/snippet}

{#snippet openScreenTab()}
  <OpenInDock tab="screen" controlId={core?.id ?? ''} what="this screen" compact />
{/snippet}

{#if pixel}
  <div class="lcd-inspector" class:screen-dock-editor={!!dockGroup} class:appearance={dockGroup === 'appearance'}>
  {#if !dockGroup || dockGroup === 'screen'}
  <div class="screen-section" class:wide={false} data-screen-section="Screen">
  <PropertySection title="Screen" icon={Monitor} tools={dockGroup ? undefined : openScreenTab}>
    <PropertyCell label="Pixels W" span={1} compact hint="Grid resolution: pixel columns. All element coordinates refer to this grid.">
      <NumberCell label="W" value={pixel.pixelsW ?? 128} defaultValue={128} step={1} min={8} max={1024} onchange={(value) => set('pixelsW', Math.round(value))} />
    </PropertyCell>
    <PropertyCell label="Pixels H" span={1} compact hint="Grid resolution: pixel rows.">
      <NumberCell label="H" value={pixel.pixelsH ?? 64} defaultValue={64} step={1} min={8} max={1024} onchange={(value) => set('pixelsH', Math.round(value))} />
    </PropertyCell>
    <PropertyCell label="Grid" span={2} hint="The working resolution all X/Y/W/H values refer to.">
      <span class="hint-note">{pixelsW} × {pixelsH} px</span>
    </PropertyCell>
    <PropertyCell label="Palette" span={2} hint="Ready-made lit/unlit/backlight colour set. Colours stay editable below.">
      <select class="val" value={pixel.palette ?? 'oledWhite'} onchange={(event) => applyPalette(event.target.value)}>
        {#each paletteEntries as [id, entry]}
          <option value={id}>{entry.label}</option>
        {/each}
      </select>
    </PropertyCell>
    <PropertyCell label="Image" span={3} hint="Static image dithered onto the grid (drawn behind the elements). Clear to remove.">
      <input class="val" type="file" accept="image/*" onchange={onPickImage} />
    </PropertyCell>
    <PropertyCell label="Render" span={1} hint="Dither and keep-colour for the image. Hover a chip for its name.">
      <FlagStrip
        flags={[
          { key: 'imageDither', title: 'Dither — Floyd–Steinberg dither vs hard threshold', on: pixel.imageDither !== false, icon: Grip },
          { key: 'imageColour', title: "Colour — keep the image's colours (posterized, LED-panel look) instead of 1-bit dots", on: pixel.imageColour === true, icon: Palette },
        ]}
        ontoggle={(key) => toggle(key, key === 'imageDither')}
      />
    </PropertyCell>
    {#if pixel.imageSrc}
      <PropertyCell label="Clear Image" span={4} hint="Remove the image.">
        <button class="val add-field" type="button" onclick={() => set('imageSrc', '')}>Clear image</button>
      </PropertyCell>
    {/if}
  </PropertySection>
  </div>
  {/if}

  {#if !dockGroup || dockGroup === 'pages'}
  <div class="screen-section" class:wide={true} data-screen-section="Layouts">
  <PropertySection title="Layouts" icon={LayoutGrid}>
    {#snippet tools()}
      {#if layouts.length === 0}
        <button class="hdr-add" type="button" title="Multiple element scenes for one screen, switched by the Pages rules. Enabling moves current elements into Layout 1." onclick={() => addLayout()}>+ Enable</button>
      {/if}
    {/snippet}
    {#if layouts.length > 0}
      <PropertyCell label="Edit / Preview Layout" span={4} hint="Which layout the Elements table edits and previews. Runtime switching follows the Pages rules.">
        <div class="field-row">
          <select class="val" value={String(editLayout?.id ?? '')} onchange={(event) => selectEditLayout(event.target.value)}>
            {#each layouts as l, li}
              <option value={String(l.id)}>{layoutLabel(l, li)}</option>
            {/each}
          </select>
          <button class="val erm" type="button" onclick={() => addLayout()} title="Add layout">＋</button>
          <button class="val erm" type="button" onclick={() => duplicateLayout(editLayout?.id)} title="Duplicate layout">⧉</button>
          <button class="val erm" type="button" onclick={() => removeLayout(editLayout?.id)} title="Remove layout">✕</button>
        </div>
      </PropertyCell>
      <PropertyCell label="Name" span={4} hint="Layout name, used by the Pages rules and by scripts. Scripts also reach it by its number, as listed above.">
        <input class="val" type="text" value={editLayout?.name ?? ''} oninput={(event) => renameLayout(editLayout?.id, event.target.value)} />
      </PropertyCell>
      <PropertyCell label="Transition" span={2} hint="Animate the new layout in when switching (runtime preview).">
        <Segmented
          ariaLabel="Layout transition"
          value={pixel.layoutTransition ?? 'none'}
          options={[
            { value: 'none', label: 'None' },
            { value: 'fade', label: 'Fade in' },
            { value: 'slide', label: 'Slide in' },
          ]}
          onchange={(v) => set('layoutTransition', v)}
        />
      </PropertyCell>
      <PropertyCell label="Duration" span={2} hint="Transition length (ms).">
        <PropertyScrub value={pixel.transitionMs ?? 250} step={50} min={0} max={2000} defaultValue={250} onchange={(value) => set('transitionMs', Math.max(0, Math.round(value)))} />
      </PropertyCell>
    {/if}
  </PropertySection>
  </div>
  {/if}

  {#if layouts.length > 0}
    {#if !dockGroup || dockGroup === 'pages'}
  <div class="screen-section" class:wide={true} data-screen-section="Pages">
  <PropertySection title="Pages" icon={Files}>
      {#snippet tools()}
        <button class="hdr-add" type="button" title="Add a selector value/range → layout rule. Rules match top-to-bottom; put specific ones first." onclick={() => addSelectorRow()}>+ Rule</button>
        <button class="hdr-add" type="button" title="Add a transient page shown on a control change (for N ms, or until a change)." onclick={() => addOverlay()}>+ Overlay</button>
      {/snippet}
      <PropertyCell label="Selector" span={4} hint="A control whose value selects the resting layout (e.g. a mode/preset combobox).">
        <select class="val" value={pages.selectorSourceId ?? ''} onchange={(event) => setPageProp('selectorSourceId', event.target.value)}>
          <option value="">None (always default)</option>
          {#each allSources as src}
            <option value={src.id}>{src.name}</option>
          {/each}
        </select>
      </PropertyCell>
      <PropertyCell label="Default" span={4} hint="Resting layout when no selector value matches.">
        <select class="val" value={pages.defaultLayoutId ?? ''} onchange={(event) => setPageProp('defaultLayoutId', event.target.value)}>
          {#each layouts as l, li}
            <option value={String(l.id)}>{layoutLabel(l, li)}</option>
          {/each}
        </select>
      </PropertyCell>
      {#each (pages.selectorMap ?? []) as m, i (i)}
        {@const op = String(m.op ?? 'eq')}
        <PropertyCell label={`When ${op}`} span={4} hint="Selector value (or range) → layout to show. Numeric operators compare against a range control's value.">
          <div class="field-row">
            <select class="val en2" title="Match operator" value={op} onchange={(event) => setSelectorRow(i, 'op', event.target.value)}>
              <option value="eq">=</option>
              <option value="ne">≠</option>
              <option value="lt">&lt;</option>
              <option value="le">≤</option>
              <option value="gt">&gt;</option>
              <option value="ge">≥</option>
              <option value="between">a–b</option>
            </select>
            {#if (op === 'eq' || op === 'ne') && selectorOptions}
              <select class="val" title="Selector value" value={String(m.when ?? '')} onchange={(event) => setSelectorRow(i, 'when', event.target.value)}>
                <option value="">(value)</option>
                {#each selectorOptions as opt}
                  <option value={opt.value}>{opt.label}</option>
                {/each}
              </select>
            {:else if op === 'eq' || op === 'ne'}
              <input class="val en" type="text" title="Selector value" placeholder="value" value={m.when ?? ''} oninput={(event) => setSelectorRow(i, 'when', event.target.value)} />
            {:else}
              <span class="en nc-wrap" title="Threshold"><NumberCell value={m.when ?? ''} step={1} onchange={(value) => setSelectorRow(i, 'when', value)} /></span>
              {#if op === 'between'}
                <span class="en nc-wrap" title="Upper bound"><NumberCell value={m.when2 ?? ''} step={1} onchange={(value) => setSelectorRow(i, 'when2', value)} /></span>
              {/if}
            {/if}
            <select class="val" title="Layout" value={String(m.layoutId ?? '')} onchange={(event) => setSelectorRow(i, 'layoutId', event.target.value)}>
              {#each layouts as l, li}
                <option value={String(l.id)}>{layoutLabel(l, li)}</option>
              {/each}
            </select>
            <button class="val rule-move" type="button" title="Move rule up" disabled={i === 0} onclick={() => moveSelectorRow(i, -1)}>▲</button>
            <button class="val rule-move" type="button" title="Move rule down" disabled={i === (pages.selectorMap ?? []).length - 1} onclick={() => moveSelectorRow(i, 1)}>▼</button>
            <button class="val erm" type="button" onclick={() => removeSelectorRow(i)} title="Remove">✕</button>
          </div>
        </PropertyCell>
      {/each}

      {#each (pages.overlays ?? []) as ov, i (ov.id ?? i)}
        <PropertyCell label={`Overlay ${i + 1}`} span={4} hint="Transiently show a layout when a control changes.">
          <div class="field-row">
            <select class="val" title="Layout" value={String(ov.layoutId ?? '')} onchange={(event) => setOverlay(i, 'layoutId', event.target.value)}>
              {#each layouts as l, li}
                <option value={String(l.id)}>{layoutLabel(l, li)}</option>
              {/each}
            </select>
            <select class="val" title="On change of" value={ov.sourceId ?? ''} onchange={(event) => setOverlay(i, 'sourceId', event.target.value)}>
              <option value="">(trigger)</option>
              {#each allSources as src}
                <option value={src.id}>{src.name}</option>
              {/each}
            </select>
            <select class="val en2" title="Dismiss" value={ov.dismiss ?? 'timer'} onchange={(event) => setOverlay(i, 'dismiss', event.target.value)}>
              <option value="timer">for</option>
              <option value="untilChange">until</option>
            </select>
            {#if (ov.dismiss ?? 'timer') === 'timer'}
              <span class="en nc-wrap" title="Duration ms"><NumberCell value={ov.duration ?? 800} defaultValue={800} step={1} min={0} onchange={(value) => setOverlay(i, 'duration', Math.round(value))} /></span>
            {/if}
            <button class="val erm" type="button" onclick={() => removeOverlay(i)} title="Remove">✕</button>
          </div>
        </PropertyCell>
      {/each}
    </PropertySection>
  </div>
  {/if}
  {/if}

  {#if !dockGroup || dockGroup === 'content'}
  <div class="screen-section" class:wide={true} data-screen-section="Elements">
  <PropertySection title="Elements" icon={Shapes}>
    {#snippet tools()}
      <button class="hdr-add" type="button" title="Add a pixel-addressed element. Text kinds draw at X/Y with font height H; widgets fill the X/Y/W/H rect." onclick={() => addElement()}>+ Element</button>
      <button class="hdr-add" type="button" title="Add a control that ★ Active may follow." onclick={() => addScope()}>+ Scope</button>
    {/snippet}
    <div class="grid-units">
      <strong>{pixelsW} × {pixelsH} dots</strong> · 1 unit = 1 dot in this screen's grid.
      X/Y start at the top-left (0, 0); W/H count dot columns/rows.
      <span>For text, H is the font height and W is the alignment/clip width (0 = automatic).
      Select a row to outline its area in the Editor.</span>
    </div>
    {#if elements.length > 0}
      <div class="el-head">
        <span class="el-num">#</span>
        <span class="esel">Kind</span>
        <span class="en">X<br />dots</span>
        <span class="en">Y<br />dots</span>
        <span class="en">W<br />dots</span>
        <span class="en">H<br />dots</span>
        <span class="esel">Source</span>
        <span class="erm"></span>
        <span class="erm"></span>
      </div>
    {/if}
    {#each elements as el, i (el.id ?? i)}
      <!-- svelte-ignore a11y_no_static_element_interactions -->
      <div class="el-row" class:element-selected={selectedElementId === pixelElementId(el, i)}
        onpointerdown={() => selectElement(i)} onfocusin={() => selectElement(i)}>
        <button type="button" class="el-num element-select" aria-label={`Select element ${i + 1}`}
          aria-pressed={selectedElementId === pixelElementId(el, i)} onclick={() => selectElement(i)}>#{i + 1}</button>
        <select class="val esel" title="Element kind" value={el.kind ?? 'vbar'} onchange={(event) => setElement(i, 'kind', event.target.value)}>
          {#each ELEMENT_KINDS as kind}
            <option value={kind}>{kind}</option>
          {/each}
        </select>
        <span class="en nc-wrap" title="X: dot columns from the left edge (0-based)"><NumberCell value={el.x ?? 0} defaultValue={0} step={1} onchange={(value) => setElement(i, 'x', Math.round(value))} /></span>
        <span class="en nc-wrap" title="Y: dot rows from the top edge (0-based)"><NumberCell value={el.y ?? 0} defaultValue={0} step={1} onchange={(value) => setElement(i, 'y', Math.round(value))} /></span>
        <span class="en nc-wrap" title="Width in dot columns; for text: alignment/clip width (0 = automatic)"><NumberCell value={el.w ?? 0} defaultValue={0} step={1} onchange={(value) => setElement(i, 'w', Math.round(value))} /></span>
        <span class="en nc-wrap" title="Height in dot rows; for text: font height"><NumberCell value={el.h ?? 8} defaultValue={8} step={1} onchange={(value) => setElement(i, 'h', Math.round(value))} /></span>
        {#if el.kind === 'static'}
          <input class="val etext" type="text" placeholder="caption text" value={el.text ?? ''} oninput={(event) => setElement(i, 'text', event.target.value)} />
        {:else if el.kind === 'icon'}
          <select class="val esel" title="Icon glyph" value={el.icon ?? 'play'} onchange={(event) => setElement(i, 'icon', event.target.value)}>
            {#each ICON_NAMES as name}
              <option value={name}>{name}</option>
            {/each}
          </select>
        {:else if el.kind === 'bitmap'}
          <span class="val esel bitmap-hint" title="Freehand pixel art — set W/H, then paint in the … panel">paint ↓</span>
        {:else if el.kind === 'clock'}
          <select class="val esel" title="Clock format (current time)" value={el.clockFormat ?? 'hm'} onchange={(event) => setElement(i, 'clockFormat', event.target.value)}>
            <option value="hm">HH:MM</option>
            <option value="hms">HH:MM:SS</option>
            <option value="hm12">h:MM (12h)</option>
            <option value="hms12">h:MM:SS (12h)</option>
            <option value="date">YYYY-MM-DD</option>
          </select>
        {:else if el.kind === 'anim'}
          <select class="val esel" title="Animation source: an uploaded file or a built-in preset" value={el.animMode ?? 'preset'} onchange={(event) => setElement(i, 'animMode', event.target.value)}>
            <option value="preset">preset</option>
            <option value="file">file</option>
          </select>
        {:else}
          <select class="val esel" title="Source component" value={elementSourceValue(el)} onchange={(event) => setElement(i, 'sourceId', event.target.value)}>
            <option value="">(source)</option>
            <option value="@active">★ Active</option>
            <option value="@edit">✎ This screen's text</option>
            {#each allSources as src}
              <option value={src.id}>{src.name}</option>
            {/each}
          </select>
          {#if isActiveSource(el.sourceId)}
            <select class="val en2" title="Active kind filter (only follow controls of this kind)" value={activeFilterOf(el.sourceId)} onchange={(event) => setElementActiveKind(i, event.target.value)}>
              <option value="">any</option>
              <option value="value">slid</option>
              <option value="switch">btn</option>
              <option value="choice">sel</option>
            </select>
          {/if}
        {/if}
        <button class="val erm" type="button" class:eopen={expandedElementId === String(el.id ?? i)} onclick={() => toggleElementExtras(String(el.id ?? i))} title="More element settings">…</button>
        <button class="val erm" type="button" onclick={() => duplicateElement(i)} title="Duplicate element">⧉</button>
        <button class="val erm" type="button" onclick={() => removeElement(i)} title="Remove element">✕</button>
      </div>
      {#if expandedElementId === String(el.id ?? i)}
        <div class="el-extra">
          {#if el.kind === 'bitmap'}
            {@const bd = bitmapDims(el)}
            <div class="ex-row">
              <span class="elcol"><SwatchCluster swatches={[
                { key: 'colour', label: 'Colour', value: el.colour || 'FF2BE86A', target: { type: 'callback', apply: (hex) => setElement(i, 'colour', hex) } },
              ]} /></span>
              <button class="val add-field" type="button" onclick={() => clearPaint(i)}>Clear</button>
              <button class="val add-field" type="button" onclick={() => invertPaint(i, el)}>Invert</button>
              <span class="ex-lab">{bd.w}×{bd.h}</span>
              <button class="val erm" type="button" onclick={() => moveElement(i, -1)} title="Move up" disabled={i === 0}>▲</button>
              <button class="val erm" type="button" onclick={() => moveElement(i, 1)} title="Move down" disabled={i === elements.length - 1}>▼</button>
            </div>
            {#if bd.w * bd.h <= PAINT_MAX}
              {@const bits = paintBits(el)}
              <div class="paint-grid" style={`grid-template-columns: repeat(${bd.w}, 1fr); max-width:${bd.w * 16}px;`}>
                {#each bits.split('') as bit, idx (idx)}
                  <button type="button" class="paint-cell" class:on={bit === '1'} aria-label={`pixel ${idx % bd.w},${Math.floor(idx / bd.w)}`} onclick={() => togglePaintBit(i, el, idx)}></button>
                {/each}
              </div>
            {:else}
              <span class="hint-note">Grid is {bd.w}×{bd.h} — too large to paint here (max {PAINT_MAX} cells). Reduce W/H to edit.</span>
            {/if}
          {:else}
          <div class="ex-row">
            {#if el.kind === 'anim'}
              {#if (el.animMode ?? 'preset') === 'file'}
                <input class="val ex-fill" type="file" accept="image/*" title="Animated GIF/APNG/WebP, or a sprite sheet" onchange={(event) => onPickElementAnim(i, event)} />
                <span class="en nc-wrap" title="Sprite frame count (0 = animated file)"><NumberCell value={el.animFrames ?? 0} defaultValue={0} step={1} min={0} max={180} onchange={(value) => setElement(i, 'animFrames', Math.max(0, Math.round(value)))} /></span>
                <span class="en nc-wrap" title="Sprite columns (0 = single horizontal strip)"><NumberCell value={el.animSpriteCols ?? 0} defaultValue={0} step={1} min={0} max={64} onchange={(value) => setElement(i, 'animSpriteCols', Math.max(0, Math.round(value)))} /></span>
                <span class="en nc-wrap" title="Sprite FPS"><NumberCell value={el.animFps ?? 12} defaultValue={12} step={1} min={1} max={60} onchange={(value) => setElement(i, 'animFps', Math.max(1, Math.round(value)))} /></span>
                <PropertyToggle compact label="Loop" title="Loop, or hold the last frame" value={el.animLoop !== false} onchange={(next) => setElement(i, 'animLoop', next)} />
                <PropertyToggle compact label="Clr" title="Keep the file's colours (posterized) instead of 1-bit dither" value={el.animColour === true} onchange={(next) => setElement(i, 'animColour', next)} />
              {:else}
                <select class="val esel" title="Built-in effect" value={el.animPreset ?? 'wave'} onchange={(event) => setElement(i, 'animPreset', event.target.value)}>
                  <option value="wave">Wave</option>
                  <option value="scanner">Scanner</option>
                  <option value="rain">Rain</option>
                  <option value="starfield">Starfield</option>
                  <option value="spinner">Spinner</option>
                  <option value="plasma">Plasma</option>
                </select>
                <span class="en nc-wrap" title="Speed multiplier"><NumberCell value={el.animSpeed ?? 1} defaultValue={1} step={0.1} min={0.1} max={5} onchange={(value) => setElement(i, 'animSpeed', value)} /></span>
                <PropertyToggle compact label="Clr" title="Hue-cycling colour" value={el.animColour === true} onchange={(next) => setElement(i, 'animColour', next)} />
              {/if}
            {:else}
              <select class="val en2" title="Text alignment within the W box" value={el.align ?? 'left'} onchange={(event) => setElement(i, 'align', event.target.value)}>
                <option value="left">L</option>
                <option value="center">C</option>
                <option value="right">R</option>
              </select>
              <input class="val en" type="text" title="Prefix text" placeholder="pre" value={el.prefix ?? ''} oninput={(event) => setElement(i, 'prefix', event.target.value)} />
              <input class="val en" type="text" title="Suffix text" placeholder="suf" value={el.suffix ?? ''} oninput={(event) => setElement(i, 'suffix', event.target.value)} />
              <span class="en nc-wrap" title="Decimal places (value kind)"><NumberCell value={el.precision ?? 0} defaultValue={0} step={1} min={0} max={6} onchange={(value) => setElement(i, 'precision', Math.max(0, Math.round(value)))} /></span>
              <input class="val ex-fill" type="text" title="Caption under the widget, or the name override for name kind" placeholder="caption" value={el.label ?? ''} oninput={(event) => setElement(i, 'label', event.target.value)} />
              <PropertyToggle compact label="Scrl" title="Marquee-scroll the text when it overflows the W box" value={el.scroll === true} onchange={(next) => setElement(i, 'scroll', next)} />
              <PropertyToggle compact label="Wrap" title="Word-wrap into stacked lines (overrides scroll)" value={el.wrap === true} onchange={(next) => setElement(i, 'wrap', next)} />
              {#if pixel.customFont?.src}
                <select class="val en2" title="Font face" value={el.font ?? ''} onchange={(event) => setElement(i, 'font', event.target.value)}>
                  <option value="">5×7</option>
                  <option value="custom">Cust</option>
                </select>
              {/if}
              {#if el.kind === 'midiValue'}
                <PropertyToggle compact label="Hex" title="Show the MIDI value in hexadecimal (00–7F)" value={el.radix === 'hex'} onchange={(next) => setElement(i, 'radix', next ? 'hex' : 'dec')} />
              {/if}
            {/if}
            <span class="elcol"><SwatchCluster swatches={[
              { key: 'colour', label: 'Colour', value: el.colour || 'FF2BE86A', target: { type: 'callback', apply: (hex) => setElement(i, 'colour', hex) } },
            ]} /></span>
            <input class="val ecol" type="text" title="Element colour AARRGGBB or RRGGBB (empty = panel lit colour)" placeholder="colour" value={el.colour ?? ''} onchange={(event) => setElement(i, 'colour', event.target.value.trim())} />
            <PropertyToggle compact label="Vis" title="Element visible" value={el.visible !== false} onchange={(next) => setElement(i, 'visible', next)} />
            <PropertyToggle compact label="Blk" title="Blink this element on/off (~530ms)" value={el.blink === true} onchange={(next) => setElement(i, 'blink', next)} />
            <input class="val enm" type="text" title="Script name — how ce.components.pixel.text/show/x… address this element. Never drawn." placeholder="name" value={el.name ?? ''} onchange={(event) => setElement(i, 'name', event.target.value.trim())} />
            <input class="val en" type="text" title="Group name — elements in a group drag and hide together" placeholder="grp" value={el.group ?? ''} onchange={(event) => setElement(i, 'group', event.target.value.trim())} />
            {#if WIDGET_KINDS.includes(el.kind)}
              <PropertyToggle compact label="Frm" title="Outline frame" value={el.frame === true} onchange={(next) => setElement(i, 'frame', next)} />
              <PropertyToggle compact label="Tck" title="Tick marks" value={el.ticks === true} onchange={(next) => setElement(i, 'ticks', next)} />
              <PropertyToggle compact label="Pk" title="Peak-hold marker (bars)" value={el.peakHold === true} onchange={(next) => setElement(i, 'peakHold', next)} />
              <PropertyToggle compact label="Sm" title="Meter ballistics (smoothed movement)" value={el.smooth === true} onchange={(next) => setElement(i, 'smooth', next)} />
              <PropertyToggle compact label="Clr" title="VU meter colours: green/yellow/red by level" value={el.meterColours === true} onchange={(next) => setElement(i, 'meterColours', next)} />
              {#if el.kind === 'hbar' || el.kind === 'vbar'}
                <PropertyToggle compact label="Grd" title="Brightness gradient along the bar; ignored with VU colours" value={el.gradient === true} onchange={(next) => setElement(i, 'gradient', next)} />
              {/if}
            {/if}
            {#if el.kind === 'wave'}
              <select class="val en2" title="Waveform shape" value={el.waveShape ?? 'saw'} onchange={(event) => setElement(i, 'waveShape', event.target.value)}>
                <option value="sine">sin</option>
                <option value="triangle">tri</option>
                <option value="saw">saw</option>
                <option value="square">sqr</option>
              </select>
              <span class="ex-lab">Cyc</span>
              <span class="en nc-wrap" title="Cycles shown across the width"><NumberCell value={el.waveCycles ?? 2} defaultValue={2} step={0.25} min={0.25} max={16} onchange={(value) => setElement(i, 'waveCycles', value)} /></span>
              <span class="ex-lab">Spd</span>
              <span class="en nc-wrap" title="Phase scroll speed"><NumberCell value={el.waveSpeed ?? 1} defaultValue={1} step={0.1} min={0} max={10} onchange={(value) => setElement(i, 'waveSpeed', value)} /></span>
              <span class="ex-lab">Dep</span>
              <span class="en nc-wrap" title="LFO wobble depth (needs an LFO source)"><NumberCell value={el.waveDepth ?? 0.5} defaultValue={0.5} step={0.05} min={0} max={1} onchange={(value) => setElement(i, 'waveDepth', value)} /></span>
              <span class="ex-lab">Frm</span>
              <PropertyToggle compact label="Frm" title="Outline frame" value={el.frame === true} onchange={(next) => setElement(i, 'frame', next)} />
              <span class="ex-lab">Cut</span>
              <select class="val esel" title="Cutoff source: rolls off harmonics (low-pass)" value={el.cutoffSourceId ?? ''} onchange={(event) => setElement(i, 'cutoffSourceId', event.target.value)}>
                <option value="">(none)</option>
                {#each allSources as src}
                  <option value={src.id}>{src.name}</option>
                {/each}
              </select>
              <span class="ex-lab">Res</span>
              <select class="val esel" title="Resonance source: peak near the cutoff" value={el.resoSourceId ?? ''} onchange={(event) => setElement(i, 'resoSourceId', event.target.value)}>
                <option value="">(none)</option>
                {#each allSources as src}
                  <option value={src.id}>{src.name}</option>
                {/each}
              </select>
              <span class="ex-lab">LFO</span>
              <select class="val esel" title="LFO rate source: wobbles the filter" value={el.lfoSourceId ?? ''} onchange={(event) => setElement(i, 'lfoSourceId', event.target.value)}>
                <option value="">(none)</option>
                {#each allSources as src}
                  <option value={src.id}>{src.name}</option>
                {/each}
              </select>
              <span class="ex-lab">Frq</span>
              <select class="val esel" title="Frequency source: squeezes more cycles in" value={el.freqSourceId ?? ''} onchange={(event) => setElement(i, 'freqSourceId', event.target.value)}>
                <option value="">(none)</option>
                {#each allSources as src}
                  <option value={src.id}>{src.name}</option>
                {/each}
              </select>
            {/if}
            {#if el.kind === 'adsr'}
              <span class="ex-lab">Atk</span>
              <select class="val esel" title="Attack source (segment width)" value={el.attackSourceId ?? ''} onchange={(event) => setElement(i, 'attackSourceId', event.target.value)}>
                <option value="">(none)</option>
                {#each allSources as src}
                  <option value={src.id}>{src.name}</option>
                {/each}
              </select>
              <span class="ex-lab">Dec</span>
              <select class="val esel" title="Decay source (segment width)" value={el.decaySourceId ?? ''} onchange={(event) => setElement(i, 'decaySourceId', event.target.value)}>
                <option value="">(none)</option>
                {#each allSources as src}
                  <option value={src.id}>{src.name}</option>
                {/each}
              </select>
              <span class="ex-lab">Sus</span>
              <select class="val esel" title="Sustain source (plateau level)" value={el.sustainSourceId ?? ''} onchange={(event) => setElement(i, 'sustainSourceId', event.target.value)}>
                <option value="">(none)</option>
                {#each allSources as src}
                  <option value={src.id}>{src.name}</option>
                {/each}
              </select>
              <span class="ex-lab">Rel</span>
              <select class="val esel" title="Release source (segment width)" value={el.releaseSourceId ?? ''} onchange={(event) => setElement(i, 'releaseSourceId', event.target.value)}>
                <option value="">(none)</option>
                {#each allSources as src}
                  <option value={src.id}>{src.name}</option>
                {/each}
              </select>
              <PropertyToggle compact label="Fill" title="Fill under the curve" value={el.scopeFill === true} onchange={(next) => setElement(i, 'scopeFill', next)} />
              <PropertyToggle compact label="Frm" title="Outline frame" value={el.frame === true} onchange={(next) => setElement(i, 'frame', next)} />
              <PropertyToggle compact label="Tck" title="Segment ticks at A/D/S/R boundaries" value={el.ticks === true} onchange={(next) => setElement(i, 'ticks', next)} />
              <PropertyToggle compact label="Clr" title="Colour the segments (A green, D yellow, S base, R red)" value={el.meterColours === true} onchange={(next) => setElement(i, 'meterColours', next)} />
            {/if}
            {#if el.kind === 'scope'}
              <span class="ex-lab">Secs</span>
              <span class="en nc-wrap" title="Time window the trace spans"><NumberCell value={el.scopeSecs ?? 3} defaultValue={3} step={0.25} min={0.25} max={60} onchange={(value) => setElement(i, 'scopeSecs', value)} /></span>
              <PropertyToggle compact label="Fill" title="Fill under the trace" value={el.scopeFill === true} onchange={(next) => setElement(i, 'scopeFill', next)} />
              <PropertyToggle compact label="Frm" title="Outline frame" value={el.frame === true} onchange={(next) => setElement(i, 'frame', next)} />
              <PropertyToggle compact label="Clr" title="Colour the trace by level (green/yellow/red)" value={el.meterColours === true} onchange={(next) => setElement(i, 'meterColours', next)} />
            {/if}
            <button class="val erm ex-end" type="button" onclick={() => moveElement(i, -1)} title="Move up (paints earlier)" disabled={i === 0}>▲</button>
            <button class="val erm" type="button" onclick={() => moveElement(i, 1)} title="Move down (paints later, wins overlaps)" disabled={i === elements.length - 1}>▼</button>
          </div>
          {/if}
        </div>
      {/if}
    {/each}

    {#each groupNames as g (g)}
      <PropertyCell label={`Group “${g}”`} span={4} hint="Elements in this group drag together on screen; toggle to show/hide them all.">
        <PropertyToggle compact label="Visible" title="Show/hide every element in this group" value={groupVisible(g)} onchange={(next) => setGroupVisible(g, next)} />
      </PropertyCell>
    {/each}

    <PropertyCell label="@active scope" span={4} hint="Restrict the ★ Active source to these controls. Empty = any control counts.">
      <span class="hint-note">{activeScope.length === 0 ? 'Any control' : `${activeScope.length} control(s)`}</span>
    </PropertyCell>
    {#each activeScope as sid, i (i)}
      <PropertyCell label={`In scope ${i + 1}`} span={4} hint="A control that counts toward ★ Active.">
        <div class="field-row">
          <select class="val" value={sid ?? ''} onchange={(event) => setScope(i, event.target.value)}>
            <option value="">(control)</option>
            {#each allSources as src}
              <option value={src.id}>{src.name}</option>
            {/each}
          </select>
          <button class="val erm" type="button" onclick={() => removeScope(i)} title="Remove">✕</button>
        </div>
      </PropertyCell>
    {/each}
  </PropertySection>
  </div>
  {/if}

  {#if !dockGroup || dockGroup === 'motion'}
  <div class="screen-section" class:wide={false} data-screen-section="Animation">
  <PropertySection title="Animation" icon={Film}>
    <PropertyCell label="Mode" span={4} hint="Dot-matrix animation played behind the elements. File = GIF/APNG or a sprite sheet; Preset = built-in effects.">
      <select class="val" value={pixel.animMode ?? 'off'} onchange={(event) => set('animMode', event.target.value)}>
        <option value="off">Off</option>
        <option value="file">File (GIF / sprite sheet)</option>
        <option value="preset">Preset</option>
      </select>
    </PropertyCell>
    {#if String(pixel.animMode ?? 'off') === 'file'}
      <PropertyCell label="File" span={4} hint="Animated GIF/APNG/WebP (decoded frame-by-frame), or one image holding sprite frames side-by-side.">
        <input class="val" type="file" accept="image/*" onchange={onPickAnim} />
      </PropertyCell>
      <PropertyCell label="Frames" span={1} compact hint="GIF/APNG: leave at 0 to use the animation in the file. For a sprite sheet, enter the number of tiles; this is not a frame seek control.">
        <NumberCell label="Sheet frames" value={pixel.animFrames ?? 0} defaultValue={0} step={1} min={0} max={180} onchange={(value) => set('animFrames', Math.round(value))} />
      </PropertyCell>
      <PropertyCell label="Cols" span={1} compact hint="Sprite columns. 0 = single horizontal strip; set for a grid or vertical (cols=1) sheet.">
        <NumberCell label="Cols" value={pixel.animSpriteCols ?? 0} defaultValue={0} step={1} min={0} max={64} onchange={(value) => set('animSpriteCols', Math.round(value))} />
      </PropertyCell>
      <PropertyCell label="FPS" span={1} compact hint="Sprite-sheet playback rate.">
        <NumberCell label="Sheet FPS" value={pixel.animFps ?? 12} defaultValue={12} step={1} min={1} max={60} onchange={(value) => set('animFps', Math.round(value))} />
      </PropertyCell>
      <PropertyCell label="Loop" span={1} hint="Loop forever, or hold the last frame.">
        <PropertyToggle value={pixel.animLoop !== false} onchange={() => toggle('animLoop', true)} />
      </PropertyCell>
      <PropertyCell label="Colour" span={1} hint="Keep the animation's colours (posterized) instead of 1-bit dots.">
        <PropertyToggle value={pixel.animColour === true} onchange={() => toggle('animColour', false)} />
      </PropertyCell>
      {#if pixel.animSrc}
        <PropertyCell label="Clear" span={4} hint="Remove the animation file.">
          <button class="val add-field" type="button" onclick={() => set('animSrc', '')}>Clear animation</button>
        </PropertyCell>
      {/if}
    {/if}
    {#if String(pixel.animMode ?? 'off') === 'preset'}
      <PropertyCell label="Preset" span={2} hint="Built-in dot-matrix effect.">
        <select class="val" value={pixel.animPreset ?? 'wave'} onchange={(event) => set('animPreset', event.target.value)}>
          <option value="wave">Wave</option>
          <option value="scanner">Scanner</option>
          <option value="rain">Rain</option>
          <option value="starfield">Starfield</option>
          <option value="spinner">Spinner</option>
          <option value="plasma">Plasma</option>
        </select>
      </PropertyCell>
      <PropertyCell label="Speed" span={2} hint="Preset speed multiplier.">
        <PropertyScrub value={pixel.animSpeed ?? 1} step={0.1} min={0.1} max={5} defaultValue={1} onchange={(value) => set('animSpeed', value)} />
      </PropertyCell>
      <PropertyCell label="Colour" span={1} hint="Hue-cycling colour for the preset.">
        <PropertyToggle value={pixel.animColour === true} onchange={() => toggle('animColour', false)} />
      </PropertyCell>
    {/if}
  </PropertySection>
  </div>
  {/if}

  {#if !dockGroup || dockGroup === 'motion'}
  <div class="screen-section" class:wide={false} data-screen-section="Screen effects">
  <PropertySection title="Screen effects" icon={Sparkles}>
    <PropertyCell label="Power" span={2} hint="As the panel opens: the backlight and then the rows, every dot lit a moment, a VFD warming, a tube's line opening out, or a splash of words typed and held. In Preview and the plug-in.">
      <select class="val" value={pixel.powerOn ?? 'off'} onchange={(event) => set('powerOn', event.target.value)}>
        {#each PIXEL_POWER_EFFECTS as kind (kind)}<option value={kind}>{PIXEL_POWER_LABELS[kind]}</option>{/each}
      </select>
    </PropertyCell>
    {#if String(pixel.powerOn ?? 'off') === 'splash'}
      <PropertyCell label="Splash" span={2} hint="The boot splash's words, a | between lines. Empty: READY.">
        <input class="val" type="text" value={pixel.splashText ?? ''} placeholder="READY" onchange={(event) => set('splashText', event.target.value)} />
      </PropertyCell>
    {/if}
    <PropertyCell label="Change" span={2} hint="As an element's words change, in only the characters that changed: they roll up a dot at a time, flash, are typed again, leave a fading ghost, scramble, or dissolve. Typed, decoded and dissolved changes wait for a value turned without stopping to settle.">
      <select class="val" value={pixel.changeEffect ?? 'off'} onchange={(event) => set('changeEffect', event.target.value)}>
        {#each PIXEL_CHANGE_EFFECTS as kind (kind)}<option value={kind}>{PIXEL_CHANGE_LABELS[kind]}</option>{/each}
      </select>
    </PropertyCell>
    <PropertyCell label="Page" span={2} hint="As its page changes: wiped in, blanked a moment, dissolved dot by dot, pixelated coarse to fine, or its elements arriving one after another. Takes over from the layout's fade or slide.">
      <select class="val" value={pixel.pageEffect ?? 'off'} onchange={(event) => set('pageEffect', event.target.value)}>
        {#each PIXEL_PAGE_EFFECTS as kind (kind)}<option value={kind}>{PIXEL_PAGE_LABELS[kind]}</option>{/each}
      </select>
    </PropertyCell>
    <PropertyCell label="Arrive" span={2} hint="As a page shows, and as the panel opens, each element slides in from the left or drops in and bounces, one after another.">
      <select class="val" value={pixel.elementEntry ?? 'off'} onchange={(event) => set('elementEntry', event.target.value)}>
        {#each PIXEL_ENTRY_EFFECTS as kind (kind)}<option value={kind}>{PIXEL_ENTRY_LABELS[kind]}</option>{/each}
      </select>
    </PropertyCell>
    <PropertyCell label="Dim After" span={1} compact hint="Seconds with nothing new on the screen before the backlight dims; anything new wakes it. 0 = never.">
      <NumberCell label="Idle s" value={pixel.idleDim ?? 0} defaultValue={0} step={1} min={0} max={600} onchange={(value) => set('idleDim', Math.max(0, Math.round(value)))} />
    </PropertyCell>
    <PropertyCell label="Dim To" span={1} compact hint="How bright the backlight dims to, in percent.">
      <NumberCell label="Level %" value={pixel.idleLevel ?? 30} defaultValue={30} step={5} min={0} max={100} onchange={(value) => set('idleLevel', Math.max(0, Math.min(100, Math.round(value))))} />
    </PropertyCell>
    <PropertyCell label="Message Flash" span={1} hint="The backlight flashes twice as an overlay page comes up.">
      <PropertyToggle value={pixel.messageFlash === true} onchange={() => toggle('messageFlash', false)} />
    </PropertyCell>
    <PropertyCell label="Afterglow" span={1} compact hint="Phosphor: how long a dot takes to fade as it goes out, in ms, leaving trails behind what moves. 0 = at once.">
      <NumberCell label="ms" value={pixel.afterglowMs ?? 0} defaultValue={0} step={50} min={0} max={3000} onchange={(value) => set('afterglowMs', Math.max(0, Math.min(3000, Math.round(value))))} />
    </PropertyCell>
    <PropertyCell label="Refresh Roll" span={1} hint="Phosphor: a brighter band rolls down the glass, as a filmed tube's does.">
      <PropertyToggle value={pixel.refreshRoll === true} onchange={() => toggle('refreshRoll', false)} />
    </PropertyCell>
    <PropertyCell label="Burn-in" span={1} hint="Phosphor: a dot lit a few seconds stays faintly when it goes out, and heals over fifteen.">
      <PropertyToggle value={pixel.burnIn === true} onchange={() => toggle('burnIn', false)} />
    </PropertyCell>
  </PropertySection>
  </div>
  {/if}

  {#if !dockGroup || dockGroup === 'motion'}
  <div class="screen-section" class:wide={false} data-screen-section="Every element">
  <PropertySection title="Every element" icon={Shapes}>
    <PropertyCell label="Marquee" span={1} hint="Every line too long for its box scrolls, as an element's own Scroll does.">
      <PropertyToggle value={pixel.scrollAll === true} onchange={() => toggle('scrollAll', false)} />
    </PropertyCell>
    <PropertyCell label="Blink" span={1} hint="Everything on the screen blinks, as an alarm does.">
      <PropertyToggle value={pixel.blinkAll === true} onchange={() => toggle('blinkAll', false)} />
    </PropertyCell>
    <PropertyCell label="Smooth" span={1} hint="Every bar, slider and needle eases to its value.">
      <PropertyToggle value={pixel.smoothAll === true} onchange={() => toggle('smoothAll', false)} />
    </PropertyCell>
    <PropertyCell label="Peak Hold" span={1} hint="Every bar holds its peak a moment.">
      <PropertyToggle value={pixel.peakAll === true} onchange={() => toggle('peakAll', false)} />
    </PropertyCell>
    <PropertyCell label="Test Signal" span={4} hint="In Preview only: the elements with nothing behind them move, bars and needles to a signal and readings stepping, so the screen can be judged with nothing connected. Never in an exported plug-in.">
      <select class="val" value={pixel.testSignal ?? ''} onchange={(event) => set('testSignal', event.target.value)}>
        {#each PIXEL_TEST_SIGNALS as kind (kind)}<option value={kind}>{PIXEL_TEST_SIGNAL_LABELS[kind]}</option>{/each}
      </select>
    </PropertyCell>
  </PropertySection>
  </div>
  {/if}

  {#if !dockGroup || dockGroup === 'appearance'}
  <div class="screen-section" class:wide={false} data-screen-section="Colour">
  <PropertySection title="Colour" icon={Palette}>
    <PropertyCell label="Screen colours" span={4} hint="Lit dots, unlit ghost dots, screen substrate, backlight wash, glass sheen. Click a swatch to edit it (with alpha) in the Colors tab.">
      <SwatchCluster swatches={[
        { key: 'litColour', label: 'Lit', value: pixel.litColour ?? 'FFF2F2F2', target: { type: 'control', controlId: core?.id, path: 'Pixel.litColour' } },
        { key: 'unlitColour', label: 'Unlit', value: pixel.unlitColour ?? '14FFFFFF', target: { type: 'control', controlId: core?.id, path: 'Pixel.unlitColour' } },
        { key: 'screenColour', label: 'Screen', value: pixel.screenColour ?? 'FF000000', target: { type: 'control', controlId: core?.id, path: 'Pixel.screenColour' } },
        { key: 'backlightColour', label: 'Backlt', value: pixel.backlightColour ?? '4D0E5A2E', target: { type: 'control', controlId: core?.id, path: 'Pixel.backlightColour' } },
        { key: 'glassTint', label: 'Glass', value: pixel.glassTint ?? '14FFFFFF', target: { type: 'control', controlId: core?.id, path: 'Pixel.glassTint' } },
      ]} />
    </PropertyCell>
    <PropertyCell label="Reset" span={4} hint="Restore the default look (colours, brightness, dots, glass). Leaves elements, layouts and text untouched.">
      <button class="val add-field" type="button" onclick={() => resetAppearance()}>↺ Reset appearance</button>
    </PropertyCell>
  </PropertySection>
  </div>
  {/if}

  {#if !dockGroup || dockGroup === 'appearance'}
  <div class="screen-section" class:wide={false} data-screen-section="Lighting">
  <PropertySection title="Lighting" icon={Lamp} tools={dockGroup ? undefined : openLightingTab}>
    <PropertyCell label="Backlight" span={1} hint="Turn the backlight wash on or off.">
      <PropertyToggle value={pixel.backlightOn !== false} onchange={() => toggle('backlightOn', true)} />
    </PropertyCell>
    <PropertyCell label="Brightness" span={2} hint="Dot intensity (0–100).">
      <PropertyScrub value={pixel.brightness ?? 100} step={1} min={0} max={100} defaultValue={100} onchange={(value) => set('brightness', value)} />
    </PropertyCell>
    <PropertyCell label="Contrast" span={2} hint="Ghost/backlight strength (0–100).">
      <PropertyScrub value={pixel.contrast ?? 55} step={1} min={0} max={100} defaultValue={55} onchange={(value) => set('contrast', value)} />
    </PropertyCell>
    <PropertyCell label="Show" span={2} hint="Ghost dots and the design grid. Hover a chip for its name.">
      <FlagStrip
        flags={[
          { key: 'showGhost', title: 'Ghost dots — faint unlit dots (realism cue)', on: pixel.showGhost !== false, icon: Ghost },
          { key: 'showGrid', title: 'Design grid — grid overlay while editing (editor aid, never painted at runtime)', on: pixel.showGrid === true, icon: Grid3x3 },
        ]}
        ontoggle={(key) => toggle(key, key === 'showGhost')}
      />
    </PropertyCell>
    <PropertyCell label="Snap" span={1} compact hint="Snap element drags to this pixel step (0 = free). Also sets the grid spacing.">
      <NumberCell label="Snap" value={pixel.snapGrid ?? 0} defaultValue={0} step={1} min={0} max={64} onchange={(value) => set('snapGrid', Math.max(0, Math.round(value)))} />
    </PropertyCell>
    <PropertyCell label="Bright Src" span={2} hint="Drive Brightness live from a slider/knob/number in preview.">
      <select class="val" value={pixel.brightnessSourceId ?? ''} onchange={(event) => set('brightnessSourceId', event.target.value)}>
        <option value="">None</option>
        {#each valueSources as src}
          <option value={src.id}>{src.name}</option>
        {/each}
      </select>
    </PropertyCell>
    <PropertyCell label="Backlt Src" span={2} hint="A control that switches the backlight live: on while it is on, or past halfway along its range.">
      <select class="val" value={pixel.backlightSourceId ?? ''} onchange={(event) => set('backlightSourceId', event.target.value)}>
        <option value="">None</option>
        {#each allSources as src}
          <option value={src.id}>{src.name}</option>
        {/each}
      </select>
    </PropertyCell>
    <PropertyCell label="Overlays" span={2} hint="Scanlines and glass sheen. Hover a chip for its name.">
      <FlagStrip
        flags={[
          { key: 'showScanlines', title: 'Scanlines — horizontal scanline overlay', on: pixel.showScanlines === true, icon: ScanLine },
          { key: 'showGlass', title: 'Glass sheen — diagonal glass reflection overlay', on: pixel.showGlass !== false, icon: Sparkles },
        ]}
        ontoggle={(key) => toggle(key, key === 'showGlass')}
      />
    </PropertyCell>
    <PropertyCell label="Dot Shape" span={2} hint="Round (LCD/OLED) or square (blockier) dots.">
      <Segmented
        ariaLabel="Dot shape"
        value={pixel.dotShape ?? 'round'}
        options={[
          { value: 'round', label: 'Round' },
          { value: 'square', label: 'Square' },
        ]}
        onchange={(v) => set('dotShape', v)}
      />
    </PropertyCell>
    <PropertyCell label="Gamma" span={2} hint="Brightness response curve. 1 = linear; >1 lifts mid-tones, <1 crushes them.">
      <PropertyScrub value={pixel.gamma ?? 1} step={0.1} min={0.2} max={4} defaultValue={1} onchange={(value) => set('gamma', value)} />
    </PropertyCell>
    <PropertyCell label="Glow" span={2} hint="Bloom halo under lit dots (0 = crisp, 1 = strong glow).">
      <PropertyScrub value={pixel.glow ?? 0} step={0.1} min={0} max={1} defaultValue={0} onchange={(value) => set('glow', value)} />
    </PropertyCell>
    <PropertyCell label="Padding" span={1} compact hint="Inset from the bezel to the screen (px).">
      <NumberCell label="Pad" value={pixel.padding ?? 8} defaultValue={8} step={1} min={0} onchange={(value) => set('padding', value)} />
    </PropertyCell>
  </PropertySection>
  </div>
  {/if}

  {#if !dockGroup || dockGroup === 'content'}
  <div class="screen-section" class:wide={false} data-screen-section="On-screen text">
  <PropertySection title="On-screen text" icon={Pencil}>
    <PropertyCell label="Edit text" span={4} hint="The string shown by an 'edit' element bound to ✎ This screen's text.">
      <input class="val" type="text" value={pixel.editText ?? 'INIT'} oninput={(event) => set('editText', event.target.value)} />
    </PropertyCell>
    <PropertyCell label="Charset" span={2} hint="Which characters new input is limited to.">
      <select class="val" value={pixel.editCharset ?? 'upper'} onchange={(event) => set('editCharset', event.target.value)}>
        <option value="upper">A–Z 0–9</option>
        <option value="alnum">a–z A–Z 0–9</option>
        <option value="ascii">ASCII</option>
        <option value="digits">0–9</option>
      </select>
    </PropertyCell>
    <PropertyCell label="Max length" span={1} compact hint="Cap on the edited string (0 = unbounded).">
      <NumberCell label="Len" value={pixel.editMaxLength ?? 16} defaultValue={16} step={1} min={0} max={256} onchange={(value) => set('editMaxLength', Math.max(0, Math.round(value)))} />
    </PropertyCell>
  </PropertySection>
  </div>
  {/if}

  {#if !dockGroup || dockGroup === 'screen'}
  <div class="screen-section" class:wide={false} data-screen-section="Custom font">
  <PropertySection title="Custom font" icon={Type}>
    <PropertyCell label="Glyph sheet" span={4} hint="An image of glyph cells in a grid, left-to-right then top-to-bottom. Text elements set Font → Custom to use it.">
      <input class="val" type="file" accept="image/*" onchange={onPickCustomFont} />
    </PropertyCell>
    {#if pixel.customFont?.src}
      <PropertyCell label="Cell W" span={1} compact hint="Glyph cell width (px).">
        <NumberCell label="W" value={pixel.customFont?.glyphW ?? 6} defaultValue={6} step={1} min={2} max={64} onchange={(value) => setCustomFont({ glyphW: Math.max(2, Math.round(value)) })} />
      </PropertyCell>
      <PropertyCell label="Cell H" span={1} compact hint="Glyph cell height (px).">
        <NumberCell label="H" value={pixel.customFont?.glyphH ?? 8} defaultValue={8} step={1} min={2} max={64} onchange={(value) => setCustomFont({ glyphH: Math.max(2, Math.round(value)) })} />
      </PropertyCell>
      <PropertyCell label="Cols" span={1} compact hint="Glyph columns per row in the sheet.">
        <NumberCell label="Cols" value={pixel.customFont?.cols ?? 16} defaultValue={16} step={1} min={1} max={64} onchange={(value) => setCustomFont({ cols: Math.max(1, Math.round(value)) })} />
      </PropertyCell>
      <PropertyCell label="First" span={1} compact hint="Char code of the first glyph (32 = space, 65 = 'A').">
        <NumberCell label="First" value={pixel.customFont?.first ?? 32} defaultValue={32} step={1} min={0} max={255} onchange={(value) => setCustomFont({ first: Math.max(0, Math.round(value)) })} />
      </PropertyCell>
      <PropertyCell label="Remove" span={4} hint="Drop the custom font (elements fall back to the built-in face).">
        <button class="val add-field" type="button" onclick={() => set('customFont', null)}>Remove custom font</button>
      </PropertyCell>
    {/if}
  </PropertySection>
  </div>
  {/if}
  </div>
{/if}

<style>
  .grid-units { grid-column: 1 / -1; color: #AAA; font-size: 11px; line-height: 1.5; padding: 2px 0 6px; }
  .grid-units strong { color: #DDD; font-weight: 500; }
  .grid-units span { display: block; }
  .el-row.element-selected { background: #16394D; box-shadow: inset 2px 0 #5B9BD5; }
  .element-select { padding: 0; height: 24px; border: 1px solid #444; border-radius: 3px; background: #222; color: #AAA; font: inherit; cursor: pointer; }
  .element-select[aria-pressed="true"] { background: #094771; color: #FFF; border-color: #5B9BD5; }
  .rule-move { flex: 0 0 26px; width: 26px; padding: 0; }
  .screen-section { display: contents; }
  .screen-dock-editor { container: screen-properties / inline-size; display: grid; grid-template-columns: repeat(auto-fit, minmax(min(320px, 100%), 1fr)); gap: 8px; align-items: start; padding: 8px; }
  .screen-dock-editor.appearance { grid-template-columns: minmax(0, 1fr); }
  @container screen-properties (min-width: 700px) {
    .screen-dock-editor.appearance :global(.property-grid) { grid-template-columns: repeat(8, minmax(0, 1fr)); }
  }
  .screen-dock-editor .screen-section { display: block; min-width: 0; overflow-x: auto; }
  .screen-dock-editor .screen-section.wide { grid-column: 1 / -1; }
  .screen-dock-editor :global(.property-section) { margin: 0; }
  .screen-dock-editor :global(.val) { min-height: var(--pp-field-height); font-size: var(--pp-field-font); border-radius: var(--pp-field-radius); }

  .val { box-sizing: border-box; width: 100%; min-width: 0; height: var(--pp-field-height, 26px); padding: var(--pp-field-padding, 0 6px); background: var(--pp-field-bg, #1A1A1A); border: 1px solid var(--pp-field-border, #333); border-radius: var(--pp-field-radius, 3px); color: var(--pp-field-fg, #DDD); font-size: var(--pp-field-font, 11px); font-family: inherit; outline: none; }

  /* Visible keyboard focus for every inspector control + checkbox. */
  .val:focus-visible,

  .field-row {
    display: flex;
    gap: 4px;
    align-items: center;
  }

  .elcol {
    flex: 0 0 56px;
    display: flex;
  }

  .bitmap-hint {
    display: inline-flex;
    align-items: center;
    justify-content: center;
    opacity: 0.7;
    font-style: italic;
    pointer-events: none;
  }

  .paint-grid {
    display: grid;
    gap: 1px;
    margin-top: 4px;
    background: #333;
    border: 1px solid #333;
    width: fit-content;
  }

  .paint-cell {
    width: 15px;
    height: 15px;
    padding: 0;
    border: none;
    background: #141414;
    cursor: pointer;
  }

  .paint-cell.on {
    background: #2BE86A;
  }

  .paint-cell:focus-visible {
    outline: 2px solid #5B9BD5;
    outline-offset: -2px;
  }

  .add-field {
    cursor: pointer;
    text-align: center;
  }

  /* Compact add-buttons in the section header's tools slot (HeaderPill palette). */
  .hdr-add {
    height: 16px;
    padding: 0 8px;
    border-radius: 8px;
    border: 1px solid #333;
    background: #252525;
    color: #777;
    font-size: 9px;
    font-family: inherit;
    cursor: pointer;
    line-height: 1;
    text-transform: none;
    letter-spacing: 0;
    white-space: nowrap;
  }

  .hdr-add:hover {
    color: #CCC;
    border-color: #4A6E8C;
  }

  .hint-note {
    font-size: 11px;
    color: #8a8a8a;
  }

  .el-head,
  .el-row {
    grid-column: span 4;
    display: flex;
    flex-wrap: nowrap;
    gap: 3px;
    align-items: center;
  }

  .el-head {
    padding-bottom: 2px;
    border-bottom: 1px solid #333;
  }

  .el-head span {
    font-size: 10px;
    font-weight: 600;
    text-transform: uppercase;
    letter-spacing: 0.03em;
    color: #8a8a8a;
    text-align: center;
    box-sizing: border-box;
  }

  .el-head .esel { text-align: left; }

  .el-num {
    flex: 0 0 auto;
    min-width: 24px;
    text-align: center;
    font-size: 11px;
    font-weight: 600;
    color: #8a8a8a;
  }

  .el-head .en,
  .el-row .en {
    width: 44px;
    flex: 0 0 auto;
    text-align: center;
  }

  /* Fixed-width shell around a NumberCell in rows/tables: the cell fills the
     span instead of flexing the column open. */
  .nc-wrap {
    display: flex;
  }

  .el-extra .en {
    width: 44px;
    flex: 0 0 auto;
    text-align: center;
  }

  .el-extra .en2 {
    width: 48px;
    flex: 0 0 auto;
  }

  /* The script name. Wider than `grp` beside it because the things people call an element —
     title, tempo, patchName — are words rather than the three-letter tag a group is. */
  .el-extra .enm {
    width: 74px;
    flex: 0 0 auto;
  }

  .el-head .esel,
  .el-row .esel {
    flex: 1 1 70px;
    min-width: 56px;
    max-width: 120px;
  }

  .el-row .etext {
    flex: 1 1 80px;
    min-width: 60px;
  }

  .el-head .erm,
  .el-row .erm,
  .el-extra .erm {
    width: 26px;
    flex: 0 0 auto;
    margin-left: 0;
    padding-left: 0;
    padding-right: 0;
    text-align: center;
    cursor: pointer;
  }

  .el-row .erm:first-of-type { margin-left: auto; }

  .el-row .eopen {
    background: #094771;
    color: #ddd;
  }

  .el-extra {
    grid-column: span 4;
    display: flex;
    flex-direction: column;
    gap: 3px;
    padding: 3px 0 5px 24px;
    border-bottom: 1px solid #2a2a2a;
  }

  .ex-row {
    display: flex;
    flex-wrap: wrap;
    gap: 3px;
    align-items: center;
  }



  .el-extra .ecol {
    width: 78px;
    flex: 0 0 auto;
  }

  .el-extra .ex-fill {
    flex: 1 1 60px;
    min-width: 50px;
  }

  .el-extra .ex-end {
    margin-left: auto;
  }

  .ex-lab {
    flex: 0 0 auto;
    font-size: 10px;
    text-transform: uppercase;
    color: #8a8a8a;
  }

  .el-extra .erm:disabled {
    opacity: 0.4;
    cursor: default;
  }
</style>
