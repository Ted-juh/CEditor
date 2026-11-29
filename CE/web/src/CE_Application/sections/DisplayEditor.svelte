<script>
  import { controlSources } from '../utils/controlSources.js';
  import { getSection, inspectorStateNameForPath, updateInspectorControlProperty as updateControlProperty } from '../stores/controls.js';
  import { activePanel } from '../stores/panels.js';
  import { LCD_PALETTES } from '../editor/LcdDisplayRenderer.svelte';
  import { ZONE_SHOW_KINDS, WIDGET_ZONE_KINDS, isActiveSource, activeFilterOf, BAR_CHARS } from '../utils/lcdZones.js';
  import {
    GLYPH_SLOTS, GLYPH_W, GLYPH_H, parseGlyph, glyphPath, emptyGlyphSlots,
    toggleGlyphBit, invertGlyphBits, shiftGlyphBits, barGlyphSet,
  } from '../utils/lcdUserGlyphs.js';
  import { SECTION_DEFAULTS } from '../models/sectionDefaults.js';
  import { CHANGE_EFFECTS, CHANGE_LABELS, PAGE_EFFECTS, PAGE_LABELS, POWER_EFFECTS, POWER_LABELS } from '../utils/lcdEffects.js';
  import { lcdDesignLayoutIds, setLcdDesignLayout } from '../stores/lcdDesignLayout.js';
  // Reset only appearance (never content: layouts/zones/text/sources).
  const APPEARANCE_KEYS = ['litColour', 'unlitColour', 'screenColour', 'backlightColour', 'glassTint',
    'backlightOn', 'brightness', 'contrast', 'showGhost'];
  function resetAppearance() {
    const d = SECTION_DEFAULTS.Display ?? {};
    for (const k of APPEARANCE_KEYS) if (k in d) set(k, d[k]);
  }
  import PropertyCell from '../properties/PropertyCell.svelte';
  import PropertySection from '../properties/PropertySection.svelte';
  import PropertyToggle from '../properties/PropertyToggle.svelte';
  import PropertyScrub from '../properties/PropertyScrub.svelte';
  import NumberCell from '../properties/NumberCell.svelte';
  import FlagStrip from '../properties/FlagStrip.svelte';
  import Segmented from '../properties/Segmented.svelte';
  import SwatchCluster from '../properties/SwatchCluster.svelte';
  import OpenInDock from '../properties/OpenInDock.svelte';
  import Ghost from 'lucide-svelte/icons/ghost';
  import ScanLine from 'lucide-svelte/icons/scan-line';
  import Grid3x3 from 'lucide-svelte/icons/grid-3x3';
  import Sparkles from 'lucide-svelte/icons/sparkles';
  import Monitor from 'lucide-svelte/icons/monitor';
  import Type from 'lucide-svelte/icons/type';
  import Hash from 'lucide-svelte/icons/hash';
  import Pencil from 'lucide-svelte/icons/pencil';
  import LayoutGrid from 'lucide-svelte/icons/layout-grid';
  import Files from 'lucide-svelte/icons/files';
  import Film from 'lucide-svelte/icons/film';
  import Palette from 'lucide-svelte/icons/palette';
  import Lamp from 'lucide-svelte/icons/lamp';
  import Play from 'lucide-svelte/icons/play';
  import Square from 'lucide-svelte/icons/square';
  import PenTool from 'lucide-svelte/icons/pen-tool';

  let { control = null, dockGroup = '' } = $props();

  let editLayoutId = $derived($lcdDesignLayoutIds[core?.id] ?? '');

  let core = $derived(getSection(control, 'Core'));
  let display = $derived(getSection(control, 'Display'));
  let rows = $derived(Math.max(1, Math.round(Number(display?.rows ?? 2))));
  let lines = $derived(Array.isArray(display?.lines) ? display.lines : []);
  let paletteEntries = $derived(Object.entries(LCD_PALETTES));

  // Any control on the panel (for zone/page linking — buttons, comboboxes, etc.).
  let allSources = $derived(
    controlSources($activePanel?.controls, 'any', core?.id)
  );

  // Value-producing controls on the panel (slider / knob / range / number) that
  // can drive this display's value.
  let valueSources = $derived(
    controlSources($activePanel?.controls, 'range', core?.id)
  );

  function set(prop, value, stateName = undefined) {
    if (!core?.id) return;
    updateControlProperty(core.id, `Display.${prop}`, value, stateName);
  }

  // On picking a source, adopt its value range so pct/bar tokens scale correctly.
  function setValueSource(id) {
    set('valueSourceId', id);
    if (!id) return;
    const src = ($activePanel?.controls ?? []).find((c) => String(c?._children?.Core?.id ?? '') === id);
    const b = src?._children?.Behavior;
    if (b) {
      if (Number.isFinite(Number(b.min))) set('valueMin', Number(b.min));
      if (Number.isFinite(Number(b.max))) set('valueMax', Number(b.max));
    }
  }

  // --- Extra value fields (addressed as v2/p2/b2, v3/...) ---
  let extraFields = $derived(Array.isArray(display?.fields) ? display.fields : []);

  function addField() {
    set('fields', [...extraFields, { sourceId: '', value: 0, min: 0, max: 127, precision: 0, prefix: '', suffix: '' }]);
  }
  function removeField(index) {
    const next = [...extraFields];
    next.splice(index, 1);
    set('fields', next);
  }
  function setField(index, prop, value) {
    if (!core?.id) return;
    updateControlProperty(core.id, `Display.fields.${index}.${prop}`, value);
  }
  function setFieldSource(index, id) {
    setField(index, 'sourceId', id);
    if (!id) return;
    const src = ($activePanel?.controls ?? []).find((c) => String(c?._children?.Core?.id ?? '') === id);
    const b = src?._children?.Behavior;
    if (b) {
      if (Number.isFinite(Number(b.min))) setField(index, 'min', Number(b.min));
      if (Number.isFinite(Number(b.max))) setField(index, 'max', Number(b.max));
    }
  }

  /* --- The eight CGRAM slots -------------------------------------------------------------
   *
   * Until this the slots were reachable only from a script (`lcd.glyph`) or by hand-editing the
   * saved panel, which made the feature real and unusable: the authoring form is forty characters
   * of '#' and '.', and nobody draws a picture that way.
   *
   * One grid at a time rather than eight side by side. Eight 5x8 grids at a clickable size is
   * 320 buttons and about 500px of a 550px-wide inspector, and the strip of previews above the
   * grid does the job the eight grids would have done — you can see all eight at once and pick
   * one. The previews are the SAME glyphPath the renderer draws from, so what the strip shows is
   * what the screen will show rather than a second implementation of the picture.
   */
  let glyphs = $derived(() => {
    const list = Array.isArray(display?.glyphs) ? display.glyphs : [];
    // Always eight, exactly as CGRAM always is — a display saved before the slots existed, or one
    // whose list was truncated, still edits rather than showing a short strip.
    return Array.from({ length: GLYPH_SLOTS }, (_, i) => list[i] ?? { bits: '', for: '' });
  });
  let glyphSlot = $state(0);
  let editedGlyph = $derived(glyphs()[glyphSlot] ?? { bits: '', for: '' });
  let editedGlyphRows = $derived(parseGlyph(editedGlyph.bits));

  function setGlyph(slot, prop, value) {
    const next = glyphs().map((g, i) => (i === slot ? { ...g, [prop]: value } : g));
    set('glyphs', next);
  }
  function paintGlyph(x, y) { setGlyph(glyphSlot, 'bits', toggleGlyphBit(editedGlyph.bits, x, y)); }
  function nudgeGlyph(dx, dy) { setGlyph(glyphSlot, 'bits', shiftGlyphBits(editedGlyph.bits, dx, dy)); }
  /** Claiming a character twice is last-one-wins in the renderer, so the picker says who has it. */
  function glyphClaiming(ch) {
    return glyphs().findIndex((g, i) => i !== glyphSlot && String(g?.for ?? '') === ch && parseGlyph(g?.bits));
  }

  function toggle(prop, defaultOn = true) {
    const current = display?.[prop];
    const isOn = current === undefined ? defaultOn : current !== false;
    set(prop, !isOn);
  }

  // Applying a palette writes its colours into the Display section; individual
  // colours stay editable afterwards.
  function applyPalette(id) {
    const p = LCD_PALETTES[id];
    if (!p) return;
    set('palette', id);
    set('litColour', p.lit);
    set('unlitColour', p.unlit);
    set('screenColour', p.screen);
    set('backlightColour', p.backlight);
  }

  // The Text rows edit the display's lines, or, once it has layouts, the text of the layout being
  // edited: a layout draws its own text where no zone paints, and that is what a script writes.
  function setLine(index, value) {
    if (!editLayout) {
      set(`lines.${index}`, String(value ?? ''));
      return;
    }
    withLayout(editLayout.id, (l) => {
      const text = Array.isArray(l.lines) ? l.lines : [];
      l.lines = Array.from({ length: Math.max(text.length, index + 1) }, (_, r) => (r === index ? String(value ?? '') : String(text[r] ?? '')));
    });
  }

  function onPickImage(event) {
    const file = event?.target?.files?.[0];
    if (!file || !core?.id) return;
    const targetId = core.id;
    const targetState = inspectorStateNameForPath('Display.imageSrc');
    const reader = new FileReader();
    reader.onload = () => {
      if (core?.id !== targetId) return;
      updateControlProperty(targetId, 'Display.imageSrc', String(reader.result ?? ''), targetState);
    };
    reader.readAsDataURL(file);
  }

  function onPickAnim(event) {
    const file = event?.target?.files?.[0];
    if (!file || !core?.id) return;
    const targetId = core.id;
    const targetState = inspectorStateNameForPath('Display.animSrc');
    const reader = new FileReader();
    reader.onload = () => {
      if (core?.id !== targetId) return;
      if (file.type === 'image/gif') updateControlProperty(targetId, 'Display.animFrames', 0, targetState);
      updateControlProperty(targetId, 'Display.animSrc', String(reader.result ?? ''), targetState);
    };
    reader.readAsDataURL(file);
  }

  // --- Zones / layouts / pages ---
  let layouts = $derived(Array.isArray(display?.layouts) ? display.layouts : []);
  // The layout the zone table edits; the canvas mirrors it via the transient
  // design-layout store (set in selectEditLayout), so edit and preview agree.
  let editLayout = $derived(
    layouts.find((l) => String(l?.id) === String(editLayoutId))
    ?? layouts[0] ?? null
  );
  // What the Text rows show: the layout's own text while there are layouts, the lines otherwise.
  let textRows = $derived(editLayout ? (Array.isArray(editLayout.lines) ? editLayout.lines : []) : lines);
  let editLayoutNumber = $derived(editLayout ? layouts.indexOf(editLayout) + 1 : 0);
  // A layout as the lists show it: its number, which is how a script addresses it, and its name.
  function layoutLabel(layout, index) {
    return `${index + 1} · ${layout?.name || layout?.id || ''}`;
  }
  let pages = $derived(display?.pages ?? {});
  // Known values of the Pages selector control, so the "When" field can be a
  // pick-list instead of a guessing game. null = free numeric/text entry.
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
  let cols = $derived(Math.max(1, Math.round(Number(display?.cols ?? 16))));

  function genId(prefix) {
    return `${prefix}${Math.random().toString(36).slice(2, 8)}${Date.now().toString(36).slice(-3)}`;
  }
  function commitLayouts(next) { set('layouts', next); }
  function cloneLayouts() { return $state.snapshot(layouts); }
  function commitPages(next) { set('pages', next); }
  function clonePages() { return $state.snapshot(pages ?? {}); }

  // Select which layout the zone table edits, and preview it on the canvas via
  // the transient design-layout store (view state only — never saved).
  function selectEditLayout(id) {
    setLcdDesignLayout(core?.id, id);
  }
  function addLayout() {
    const next = cloneLayouts();
    const id = genId('lay_');
    // The first layout takes the lines as its text, so what the display shows does not vanish on
    // Enable (the Pixel Display's first layout adopts its elements the same way).
    const text = next.length === 0 ? lines.map((line) => String(line ?? '')) : [];
    next.push({ id, name: `Layout ${next.length + 1}`, lines: text, zones: [] });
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
    for (const z of (Array.isArray(copy.zones) ? copy.zones : [])) z.id = genId('z_');
    next.splice(next.indexOf(src) + 1, 0, copy);
    commitLayouts(next);
    setLcdDesignLayout(core?.id, copy.id);
  }
  function withLayout(id, mutate) {
    const next = cloneLayouts();
    const l = next.find((x) => String(x.id) === String(id));
    if (!l) return;
    mutate(l);
    commitLayouts(next);
  }
  function renameLayout(id, name) {
    const next = cloneLayouts();
    const l = next.find((x) => String(x.id) === String(id));
    if (l) { l.name = String(name ?? ''); commitLayouts(next); }
  }
  function withEditLayout(mutate) {
    if (!editLayout) return;
    const next = cloneLayouts();
    const l = next.find((x) => String(x.id) === String(editLayout.id));
    if (!l) return;
    l.zones = Array.isArray(l.zones) ? l.zones : [];
    mutate(l);
    commitLayouts(next);
  }
  function addZone() {
    withEditLayout((l) => l.zones.push({
      id: genId('z_'), row: 1, colStart: 1, colEnd: Math.min(cols, 8),
      show: 'static', sourceId: '', text: 'TEXT', align: 'left', radix: 'dec',
    }));
  }
  function removeZone(i) { withEditLayout((l) => l.zones.splice(i, 1)); }
  function duplicateZone(i) {
    withEditLayout((l) => {
      const src = l.zones[i];
      if (!src) return;
      const copy = $state.snapshot(src);
      copy.id = genId('z_');
      l.zones.splice(i + 1, 0, copy);
    });
  }
  // Reorder zones: later zones paint over earlier ones, so ▲▼ controls stacking.
  function moveZone(i, dir) {
    withEditLayout((l) => {
      const j = i + dir;
      if (j < 0 || j >= l.zones.length) return;
      const [moved] = l.zones.splice(i, 1);
      l.zones.splice(j, 0, moved);
    });
  }
  // Which zone's extra settings (prefix/suffix/…) are expanded ('' = none).
  let expandedZoneId = $state('');
  function toggleZoneExtras(key) { expandedZoneId = expandedZoneId === key ? '' : key; }
  function setZone(i, prop, value) { withEditLayout((l) => { if (l.zones[i]) l.zones[i][prop] = value; }); }
  // The Source dropdown value: any "@active#kind" collapses to "@active".
  function zoneSourceValue(z) { return isActiveSource(z?.sourceId) ? '@active' : (z?.sourceId ?? ''); }
  // Set the "@active" kind filter (''=any) by rewriting the compound source id.
  function setZoneActiveKind(i, kind) { setZone(i, 'sourceId', kind ? `@active#${kind}` : '@active'); }

  function setPageProp(prop, value) {
    const p = clonePages();
    p[prop] = value;
    commitPages(p);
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

  // Which controls count as "@active" (empty = any control).
  let activeScope = $derived(Array.isArray(display?.activeScope) ? display.activeScope : []);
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

{#if display}
  <div class="lcd-inspector" class:screen-dock-editor={!!dockGroup} class:appearance={dockGroup === 'appearance'}>
  {#if !dockGroup || dockGroup === 'screen'}
  <div class="screen-section" class:wide={false} data-screen-section="Screen">
  <PropertySection title="Screen" icon={Monitor} tools={dockGroup ? undefined : openScreenTab}>
    <PropertyCell label="Panel Type" span={String(display.panelType ?? '') === 'graphic' ? 4 : 2} hint="Character cells, a 7/14/16-segment display, or a graphic (free-pixel) dot-matrix.">
      <select class="val" value={display.panelType ?? 'character'} onchange={(event) => set('panelType', event.target.value)}>
        <option value="character">Character</option>
        <option value="segment">Segment</option>
        <option value="graphic">Graphic (dot-matrix)</option>
      </select>
    </PropertyCell>
    {#if String(display.panelType ?? '') === 'segment'}
      <PropertyCell label="Segment Type" span={2} hint="7-segment (numeric), or 14/16-segment starburst (alphanumeric).">
        <select class="val" value={String(display.segmentType ?? '16')} onchange={(event) => set('segmentType', event.target.value)}>
          <option value="7">7-segment</option>
          <option value="9">9-segment</option>
          <option value="curved9">9-segment curved (VFD)</option>
          <option value="14">14-segment</option>
          <option value="16">16-segment</option>
        </select>
      </PropertyCell>
    {/if}
    {#if String(display.panelType ?? '') === 'graphic'}
      <PropertyCell label="Pixels W" span={1} compact hint="Graphic pixel columns (0 = auto from Columns).">
        <NumberCell label="W" value={display.pixelWidth ?? 0} defaultValue={0} step={1} min={0} max={512} onchange={(value) => set('pixelWidth', Math.round(value))} />
      </PropertyCell>
      <PropertyCell label="Pixels H" span={1} compact hint="Graphic pixel rows (0 = auto from Rows).">
        <NumberCell label="H" value={display.pixelHeight ?? 0} defaultValue={0} step={1} min={0} max={512} onchange={(value) => set('pixelHeight', Math.round(value))} />
      </PropertyCell>
      <PropertyCell label="Image" span={3} hint="Optional image dithered onto the grid (overrides text). Clear to show text.">
        <input class="val" type="file" accept="image/*" onchange={onPickImage} />
      </PropertyCell>
      <PropertyCell label="Dither" span={1} hint="Floyd–Steinberg dither vs hard threshold.">
        <PropertyToggle value={display.imageDither !== false} onchange={() => toggle('imageDither', true)} />
      </PropertyCell>
      {#if display.imageSrc}
        <PropertyCell label="Clear Image" span={4} hint="Remove the image and go back to showing text.">
          <button class="val add-field" type="button" onclick={() => set('imageSrc', '')}>Clear image</button>
        </PropertyCell>
      {/if}
    {/if}
    <PropertyCell label="Palette" span={4} hint="Ready-made lit/unlit/backlight colour set. You can still tweak colours below.">
      <select class="val" value={display.palette ?? 'greenStn'} onchange={(event) => applyPalette(event.target.value)}>
        {#each paletteEntries as [id, entry]}
          <option value={id}>{entry.label}</option>
        {/each}
      </select>
    </PropertyCell>
    <PropertyCell label="Columns" span={1} compact hint="Characters per line.">
      <NumberCell label="Cols" value={display.cols ?? 16} defaultValue={16} step={1} min={1} max={64} onchange={(value) => set('cols', Math.round(value))} />
    </PropertyCell>
    <PropertyCell label="Rows" span={1} compact hint="Number of text lines.">
      <NumberCell label="Rows" value={display.rows ?? 2} defaultValue={2} step={1} min={1} max={16} onchange={(value) => set('rows', Math.round(value))} />
    </PropertyCell>
  </PropertySection>
  </div>
  {/if}

  {#if !dockGroup || dockGroup === 'content'}
  <div class="screen-section" class:wide={false} data-screen-section="Text">
  <PropertySection title="Text" icon={Type}>
    {#each Array.from({ length: rows }) as _, index}
      <PropertyCell label={`Row ${index + 1}`} span={4} hint={editLayout
        ? `Text for this row of layout ${editLayoutNumber}, shown where no zone paints. Value tokens in braces: value, pct, bar, bar:N.`
        : 'Text for this row, padded or truncated to the column count. Value tokens in braces: value, pct, bar, bar:N.'}>
        <input class="val" type="text" value={textRows[index] ?? ''} oninput={(event) => setLine(index, event.target.value)} />
      </PropertyCell>
    {/each}
  </PropertySection>
  </div>
  {/if}

  {#if !dockGroup || dockGroup === 'content'}
  <div class="screen-section" class:wide={false} data-screen-section="Value">
  <PropertySection title="Value" icon={Hash}>
    {#snippet tools()}
      <button class="hdr-add" type="button" title="Add an extra value field, addressed as v2/p2/b2, v3/... in the lines." onclick={() => addField()}>+ Add</button>
    {/snippet}
    <PropertyCell label="Source" span={4} hint="Drive the value live from another control (slider / knob / number) in preview. None = use the static value below.">
      <select class="val" value={display.valueSourceId ?? ''} onchange={(event) => setValueSource(event.target.value)}>
        <option value="">None (static value)</option>
        {#each valueSources as src}
          <option value={src.id}>{src.name}</option>
        {/each}
      </select>
    </PropertyCell>
    <PropertyCell label="Value" span={4} compact hint="Static value that drives the tokens (ignored in preview when a Source is set).">
      <NumberCell label="Val" value={display.value ?? 0} defaultValue={0} step={1} min={display.valueMin ?? 0} max={display.valueMax ?? 127} onchange={(value) => set('value', value)} />
    </PropertyCell>
    <PropertyCell label="Min" span={1} compact hint="Value range minimum (for the pct and bar tokens).">
      <NumberCell label="Min" value={display.valueMin ?? 0} defaultValue={0} step={1} onchange={(value) => set('valueMin', value)} />
    </PropertyCell>
    <PropertyCell label="Max" span={1} compact hint="Value range maximum (for the pct and bar tokens).">
      <NumberCell label="Max" value={display.valueMax ?? 127} defaultValue={127} step={1} onchange={(value) => set('valueMax', value)} />
    </PropertyCell>
    <PropertyCell label="Precision" span={1} compact hint="Decimal places for the value token.">
      <NumberCell label="Prec" value={display.valuePrecision ?? 0} defaultValue={0} step={1} min={0} max={6} onchange={(value) => set('valuePrecision', Math.round(value))} />
    </PropertyCell>
    <PropertyCell label="Prefix" span={1} hint="Text before the value token.">
      <input class="val" type="text" value={display.valuePrefix ?? ''} oninput={(event) => set('valuePrefix', event.target.value)} />
    </PropertyCell>
    <PropertyCell label="Suffix" span={1} hint="Text after the value token (e.g. dB, %).">
      <input class="val" type="text" value={display.valueSuffix ?? ''} oninput={(event) => set('valueSuffix', event.target.value)} />
    </PropertyCell>

    {#each extraFields as f, i}
      <PropertyCell label={`Field ${i + 2}`} span={4} hint={`Drives tokens v${i + 2} / p${i + 2} / b${i + 2}. Source control, min, max.`}>
        <div class="field-row">
          <select class="val" value={f.sourceId ?? ''} onchange={(event) => setFieldSource(i, event.target.value)}>
            <option value="">None</option>
            {#each valueSources as src}
              <option value={src.id}>{src.name}</option>
            {/each}
          </select>
          <span class="num nc-wrap" title="Min"><NumberCell value={f.min ?? 0} defaultValue={0} step={1} onchange={(value) => setField(i, 'min', value)} /></span>
          <span class="num nc-wrap" title="Max"><NumberCell value={f.max ?? 127} defaultValue={127} step={1} onchange={(value) => setField(i, 'max', value)} /></span>
          <button class="val rm" type="button" onclick={() => removeField(i)} title="Remove field">✕</button>
        </div>
      </PropertyCell>
    {/each}
  </PropertySection>
  </div>
  {/if}

  {#if !dockGroup || dockGroup === 'content'}
  <div class="screen-section" class:wide={false} data-screen-section="Edit Field">
  <PropertySection title="Edit Field" icon={Pencil}>
    <PropertyCell label="Text" span={4} hint="Editable text such as a preset name. Bind a zone with Show = edit to '✎ This screen's text'.">
      <input class="val" type="text" value={display.editText ?? ''} oninput={(event) => set('editText', event.target.value)} />
    </PropertyCell>
    <PropertyCell label="Charset" span={2} hint="Allowed characters. 'upper' auto-uppercases typed letters (classic patch-name set).">
      <select class="val" value={display.editCharset ?? 'upper'} onchange={(event) => set('editCharset', event.target.value)}>
        <option value="upper">A–Z 0–9 (upper)</option>
        <option value="alnum">A–z 0–9 (alnum)</option>
        <option value="ascii">ASCII</option>
        <option value="digits">Digits</option>
      </select>
    </PropertyCell>
    <PropertyCell label="Max Length" span={1} compact hint="Maximum characters (0 = unbounded). Usually match the zone width.">
      <NumberCell label="Len" value={display.editMaxLength ?? 16} defaultValue={16} step={1} min={0} max={64} onchange={(value) => set('editMaxLength', Math.round(value))} />
    </PropertyCell>
  </PropertySection>
  </div>
  {/if}

  {#if (!dockGroup || dockGroup === 'content') && String(display.panelType ?? 'character') === 'character'}
  <div class="screen-section" data-screen-section="Glyphs">
    <PropertySection title="Glyphs" icon={PenTool}>
      {#snippet tools()}
        <button class="hdr-add" type="button"
                title="Fill all eight slots with a bargraph set: one glyph per block character the bar draws with, each with a baseline foot."
                onclick={() => set('glyphs', barGlyphSet())}>Bar set</button>
        <button class="hdr-add" type="button" title="Empty every slot." onclick={() => set('glyphs', emptyGlyphSlots())}>Clear all</button>
      {/snippet}

      <PropertyCell label="Slots" span={4} hint="A real HD44780 has eight programmable 5×8 characters, and so does this. Pick one to draw it below.">
        <div class="gl-strip">
          {#each glyphs() as g, slot (slot)}
            {@const rows = parseGlyph(g?.bits)}
            <button type="button" class="gl-slot" class:sel={slot === glyphSlot}
                    title={`Slot ${slot + 1}${g?.for ? ` — stands in for ${g.for}` : ''}`}
                    onclick={() => { glyphSlot = slot; }}>
              <svg viewBox="0 0 5 8" preserveAspectRatio="xMidYMid meet" aria-hidden="true">
                {#if rows}<path d={glyphPath(rows)} />{/if}
              </svg>
              <span class="gl-num">{slot + 1}</span>
            </button>
          {/each}
        </div>
      </PropertyCell>

      <PropertyCell label={`Slot ${glyphSlot + 1}`} span={4} hint="Click a pixel to turn it on or off. An all-blank slot is 'not defined' and draws nothing — the same as empty CGRAM on the hardware.">
        <div class="gl-edit">
          <div class="gl-grid">
            {#each Array.from({ length: GLYPH_H }) as _, y}
              {#each Array.from({ length: GLYPH_W }) as _, x}
                <button type="button" class="gl-px" class:on={editedGlyphRows?.[y]?.[x] === true}
                        aria-label={`pixel ${x + 1},${y + 1}`} onclick={() => paintGlyph(x, y)}></button>
              {/each}
            {/each}
          </div>
          <div class="gl-tools">
            <div class="gl-nudge">
              <button class="val gbtn" type="button" title="Nudge up" onclick={() => nudgeGlyph(0, -1)}>▲</button>
              <span class="gl-nudge-mid">
                <button class="val gbtn" type="button" title="Nudge left" onclick={() => nudgeGlyph(-1, 0)}>◀</button>
                <button class="val gbtn" type="button" title="Nudge right" onclick={() => nudgeGlyph(1, 0)}>▶</button>
              </span>
              <button class="val gbtn" type="button" title="Nudge down" onclick={() => nudgeGlyph(0, 1)}>▼</button>
            </div>
            <button class="val gwide" type="button" onclick={() => setGlyph(glyphSlot, 'bits', invertGlyphBits(editedGlyph.bits))}>Invert</button>
            <button class="val gwide" type="button" onclick={() => setGlyph(glyphSlot, 'bits', '')}>Clear</button>
          </div>
        </div>
      </PropertyCell>

      <PropertyCell label="Stands in for" span={4} hint="Draw this glyph wherever that character appears. Claiming the eight block characters is what turns a 'bar' zone into a real segmented bargraph with a foot — the Bar set button does all eight at once. The buttons are labelled by the fraction each block fills rather than drawn as themselves, because whether the font has them at all is exactly what a glyph set stops mattering.">
        <div class="gl-claim">
          <input class="val gl-claim-in" type="text" maxlength="1" placeholder="(none)"
                 value={editedGlyph.for ?? ''} onchange={(event) => setGlyph(glyphSlot, 'for', event.target.value.slice(0, 1))} />
          {#each Array.from(BAR_CHARS) as ch, i (ch)}
            {@const taken = glyphClaiming(ch)}
            {@const eighths = i === 0 ? 8 : i}
            <button type="button" class="gl-ch" class:sel={editedGlyph.for === ch} class:taken={taken >= 0}
                    title={`${ch} — ${eighths}/8 of a cell`
                      + (taken >= 0 ? `. Slot ${taken + 1} already claims it, and the later slot wins.` : '')}
                    onclick={() => setGlyph(glyphSlot, 'for', editedGlyph.for === ch ? '' : ch)}>{eighths}/8</button>
          {/each}
        </div>
      </PropertyCell>

      <PropertyCell label="From a script" span={4} hint="The slot's own address, as on the hardware. A control character cannot be typed into a zone's text box, which is why claiming a character is the way to reach a glyph from the inspector.">
        <span class="hint-note">ce.components.lcd.glyph(screen, {glyphSlot + 1}, "…") defines it; a zone reaches it as "\u000{glyphSlot}" in its text.</span>
      </PropertyCell>
    </PropertySection>
  </div>
  {/if}

  {#if !dockGroup || dockGroup === 'pages' || dockGroup === 'content'}
  <div class="screen-section" class:wide={true} data-screen-section="Layouts">
  <PropertySection title="Layouts" icon={LayoutGrid}>
    {#snippet tools()}
      {#if layouts.length === 0}
        <button class="hdr-add" type="button" title="Compose the display from layouts of bound regions. The rows above become layout 1's text, shown where no zone paints." onclick={() => addLayout()}>+ Enable</button>
      {:else}
        <button class="hdr-add" type="button" title="Add a region to this layout." onclick={() => addZone()}>+ Zone</button>
      {/if}
    {/snippet}
    {#if layouts.length > 0}
      <PropertyCell label="Edit / Preview Layout" span={4} hint="Which layout the Zones table edits and previews. Runtime switching is set by the Pages rules.">
        <div class="field-row">
          <select class="val" value={String(editLayout?.id ?? '')} onchange={(event) => selectEditLayout(event.target.value)}>
            {#each layouts as l, li}
              <option value={String(l.id)}>{layoutLabel(l, li)}</option>
            {/each}
          </select>
          <button class="val rm" type="button" onclick={() => addLayout()} title="Add layout">＋</button>
          <button class="val rm" type="button" onclick={() => duplicateLayout(editLayout?.id)} title="Duplicate layout">⧉</button>
          <button class="val rm" type="button" onclick={() => removeLayout(editLayout?.id)} title="Remove layout">✕</button>
        </div>
      </PropertyCell>
      <PropertyCell label="Name" span={4} hint="Layout name, used by the Pages rules and by scripts. Scripts also reach it by its number, as listed above.">
        <input class="val" type="text" value={editLayout?.name ?? ''} oninput={(event) => renameLayout(editLayout?.id, event.target.value)} />
      </PropertyCell>

      {#if editLayout && (editLayout.zones ?? []).length > 0}
        <div class="zone-head">
          <span class="zone-num">#</span>
          <span class="zname">Name</span>
          <span class="zn">Row</span>
          <span class="zn">Start</span>
          <span class="zn">End</span>
          <span class="zsel">Show</span>
          <span class="zsel">Source</span>
          <span class="zn2">Kind</span>
          <span class="zn2">Al</span>
          <span class="zn2">Rdx</span>
          <span class="zn2">Ovf</span>
          <span class="rm"></span>
          <span class="rm"></span>
        </div>
      {/if}
      {#if editLayout}
        {#each (editLayout.zones ?? []) as z, i (z.id ?? i)}
          <div class="zone-cell">
            <span class="zone-num" title="Zone">#{i + 1}</span>
            <input class="val zname" type="text" title="Script name — how ce.components.lcd.zoneText, zoneShow, zoneAt… address this zone, on every layout that has one by this name. Never drawn." placeholder="name" value={z.name ?? ''} onchange={(event) => setZone(i, 'name', event.target.value.trim())} />
            <span class="zn nc-wrap" title="Row"><NumberCell value={z.row ?? 1} defaultValue={1} step={1} min={1} onchange={(value) => setZone(i, 'row', Math.round(value))} /></span>
            <span class="zn nc-wrap" title="Col start"><NumberCell value={z.colStart ?? 1} defaultValue={1} step={1} min={1} onchange={(value) => setZone(i, 'colStart', Math.round(value))} /></span>
            <span class="zn nc-wrap" title="Col end"><NumberCell value={z.colEnd ?? cols} defaultValue={cols} step={1} min={1} onchange={(value) => setZone(i, 'colEnd', Math.round(value))} /></span>
            <select class="val zsel" title="Show" value={z.show ?? 'static'} onchange={(event) => setZone(i, 'show', event.target.value)}>
              {#each ZONE_SHOW_KINDS as kind}
                <option value={kind}>{kind}</option>
              {/each}
            </select>
            {#if z.show === 'static'}
              <input class="val ztext" type="text" placeholder="caption text" value={z.text ?? ''} oninput={(event) => setZone(i, 'text', event.target.value)} />
              <select class="val zn2" title="Overflow: cut off or scroll (marquee)" value={z.scroll === true ? 'scroll' : 'cut'} onchange={(event) => setZone(i, 'scroll', event.target.value === 'scroll')}>
                <option value="cut">cut</option>
                <option value="scroll">scrl</option>
              </select>
            {:else}
              <select class="val zsel" title="Source component" value={zoneSourceValue(z)} onchange={(event) => setZone(i, 'sourceId', event.target.value)}>
                <option value="">(source)</option>
                <option value="@active">★ Active</option>
                <option value="@edit">✎ This screen's text</option>
                {#each allSources as src}
                  <option value={src.id}>{src.name}</option>
                {/each}
              </select>
              {#if isActiveSource(z.sourceId)}
                <select class="val zn2" title="Active kind filter" value={activeFilterOf(z.sourceId)} onchange={(event) => setZoneActiveKind(i, event.target.value)}>
                  <option value="">any</option>
                  <option value="value">slid</option>
                  <option value="switch">btn</option>
                  <option value="choice">sel</option>
                </select>
              {:else}
                <span class="zn2 zspacer" aria-hidden="true"></span>
              {/if}
              <select class="val zn2" title="Align" value={z.align ?? 'left'} onchange={(event) => setZone(i, 'align', event.target.value)}>
                <option value="left">L</option>
                <option value="center">C</option>
                <option value="right">R</option>
              </select>
              {#if z.show === 'midiValue'}
                <select class="val zn2" title="Radix" value={z.radix ?? 'dec'} onchange={(event) => setZone(i, 'radix', event.target.value)}>
                  <option value="dec">dec</option>
                  <option value="hex">hex</option>
                </select>
              {:else}
                <span class="zn2 zspacer" aria-hidden="true"></span>
              {/if}
              <select class="val zn2" title="Overflow: cut off or scroll (marquee)" value={z.scroll === true ? 'scroll' : 'cut'} onchange={(event) => setZone(i, 'scroll', event.target.value === 'scroll')}>
                <option value="cut">cut</option>
                <option value="scroll">scrl</option>
              </select>
            {/if}
            <button class="val rm" type="button" class:zopen={expandedZoneId === String(z.id ?? i)} onclick={() => toggleZoneExtras(String(z.id ?? i))} title="More zone settings (prefix/suffix, order, …)">…</button>
            <button class="val rm" type="button" onclick={() => removeZone(i)} title="Remove zone">✕</button>
          </div>
          {#if expandedZoneId === String(z.id ?? i)}
            <div class="zone-extra">
              <span class="zx-lab">Pre</span>
              <input class="val zn2" type="text" title="Prefix text" value={z.prefix ?? ''} oninput={(event) => setZone(i, 'prefix', event.target.value)} />
              <span class="zx-lab">Suf</span>
              <input class="val zn2" type="text" title="Suffix text" value={z.suffix ?? ''} oninput={(event) => setZone(i, 'suffix', event.target.value)} />
              <span class="zx-lab">Dec</span>
              <span class="zn nc-wrap" title="Decimal places (value kind)"><NumberCell value={z.precision ?? 0} defaultValue={0} step={1} min={0} max={6} onchange={(value) => setZone(i, 'precision', Math.max(0, Math.round(value)))} /></span>
              <span class="zx-lab">Lbl</span>
              <input class="val ztext" type="text" title="Custom label (name kind; empty = source name)" placeholder="(source name)" value={z.label ?? ''} oninput={(event) => setZone(i, 'label', event.target.value)} />
              <span class="zx-lab">Vis</span>
              <select class="val zn2" title="Zone visible" value={z.visible === false ? 'off' : 'on'} onchange={(event) => setZone(i, 'visible', event.target.value !== 'off')}>
                <option value="on">on</option>
                <option value="off">off</option>
              </select>
              {#if WIDGET_ZONE_KINDS.has(z.show)}
                <span class="zx-lab">Rows</span>
                <span class="zn nc-wrap" title="Rows tall (graphic panels)"><NumberCell value={z.rowSpan ?? 1} defaultValue={1} step={1} min={1} max={16} onchange={(value) => setZone(i, 'rowSpan', Math.max(1, Math.round(value)))} /></span>
                <span class="zx-lab">Frame</span>
                <select class="val zn2" title="Outline frame" value={z.frame === true ? 'on' : 'off'} onchange={(event) => setZone(i, 'frame', event.target.value === 'on')}>
                  <option value="off">off</option>
                  <option value="on">on</option>
                </select>
                <span class="zx-lab">Ticks</span>
                <select class="val zn2" title="Tick marks" value={z.ticks === true ? 'on' : 'off'} onchange={(event) => setZone(i, 'ticks', event.target.value === 'on')}>
                  <option value="off">off</option>
                  <option value="on">on</option>
                </select>
                <span class="zx-lab">Peak</span>
                <select class="val zn2" title="Peak-hold marker (bars)" value={z.peakHold === true ? 'on' : 'off'} onchange={(event) => setZone(i, 'peakHold', event.target.value === 'on')}>
                  <option value="off">off</option>
                  <option value="on">on</option>
                </select>
                <span class="zx-lab">Smooth</span>
                <select class="val zn2" title="Meter ballistics (smoothed movement)" value={z.smooth === true ? 'on' : 'off'} onchange={(event) => setZone(i, 'smooth', event.target.value === 'on')}>
                  <option value="off">off</option>
                  <option value="on">on</option>
                </select>
              {/if}
              <button class="val rm" type="button" onclick={() => moveZone(i, -1)} title="Move up (paints earlier)" disabled={i === 0}>▲</button>
              <button class="val rm" type="button" onclick={() => moveZone(i, 1)} title="Move down (paints later, wins overlaps)" disabled={i === (editLayout.zones ?? []).length - 1}>▼</button>
              <button class="val rm" type="button" onclick={() => duplicateZone(i)} title="Duplicate zone">⧉</button>
            </div>
          {/if}
        {/each}
      {/if}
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
        <button class="hdr-add" type="button" title="Add a control that @active is allowed to follow." onclick={() => addScope()}>+ Scope</button>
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
            <select class="val zn2" title="Match operator" value={op} onchange={(event) => setSelectorRow(i, 'op', event.target.value)}>
              <option value="eq">=</option>
              <option value="ne">≠</option>
              <option value="lt">&lt;</option>
              <option value="le">≤</option>
              <option value="gt">&gt;</option>
              <option value="ge">≥</option>
              <option value="between">a–b</option>
            </select>
            {#if (op === 'eq' || op === 'ne') && selectorOptions}
              <select class="val zsel" title="Selector value" value={String(m.when ?? '')} onchange={(event) => setSelectorRow(i, 'when', event.target.value)}>
                <option value="">(value)</option>
                {#each selectorOptions as opt}
                  <option value={opt.value}>{opt.label}</option>
                {/each}
              </select>
            {:else if op === 'eq' || op === 'ne'}
              <input class="val zn" type="text" title="Selector value" placeholder="value" value={m.when ?? ''} oninput={(event) => setSelectorRow(i, 'when', event.target.value)} />
            {:else}
              <span class="zn nc-wrap" title="Threshold"><NumberCell value={m.when ?? ''} step={1} onchange={(value) => setSelectorRow(i, 'when', value)} /></span>
              {#if op === 'between'}
                <span class="zn nc-wrap" title="Upper bound"><NumberCell value={m.when2 ?? ''} step={1} onchange={(value) => setSelectorRow(i, 'when2', value)} /></span>
              {/if}
            {/if}
            <select class="val" title="Layout" value={String(m.layoutId ?? '')} onchange={(event) => setSelectorRow(i, 'layoutId', event.target.value)}>
              {#each layouts as l, li}
                <option value={String(l.id)}>{layoutLabel(l, li)}</option>
              {/each}
            </select>
            <button class="val rule-move" type="button" title="Move rule up" disabled={i === 0} onclick={() => moveSelectorRow(i, -1)}>▲</button>
            <button class="val rule-move" type="button" title="Move rule down" disabled={i === (pages.selectorMap ?? []).length - 1} onclick={() => moveSelectorRow(i, 1)}>▼</button>
            <button class="val rm" type="button" onclick={() => removeSelectorRow(i)} title="Remove">✕</button>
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
            <select class="val zn2" title="Dismiss" value={ov.dismiss ?? 'timer'} onchange={(event) => setOverlay(i, 'dismiss', event.target.value)}>
              <option value="timer">for</option>
              <option value="untilChange">until</option>
            </select>
            {#if (ov.dismiss ?? 'timer') === 'timer'}
              <span class="zn nc-wrap" title="Duration ms"><NumberCell value={ov.duration ?? 800} defaultValue={800} step={1} min={0} onchange={(value) => setOverlay(i, 'duration', Math.round(value))} /></span>
            {/if}
            <button class="val rm" type="button" onclick={() => removeOverlay(i)} title="Remove">✕</button>
          </div>
        </PropertyCell>
      {/each}

      <PropertyCell label="@active scope" span={4} hint="Restrict the @active source to these controls only. Empty = any control counts as active.">
        <span class="hint-note">{activeScope.length === 0 ? 'Any control' : `${activeScope.length} control(s)`}</span>
      </PropertyCell>
      {#each activeScope as sid, i (i)}
        <PropertyCell label={`In scope ${i + 1}`} span={4} hint="A control that counts toward @active.">
          <div class="field-row">
            <select class="val" value={sid ?? ''} onchange={(event) => setScope(i, event.target.value)}>
              <option value="">(control)</option>
              {#each allSources as src}
                <option value={src.id}>{src.name}</option>
              {/each}
            </select>
            <button class="val rm" type="button" onclick={() => removeScope(i)} title="Remove">✕</button>
          </div>
        </PropertyCell>
      {/each}
    </PropertySection>
  </div>
  {/if}
  {/if}

  {#if String(display.panelType ?? '') === 'graphic'}
    {#if !dockGroup || dockGroup === 'motion'}
  <div class="screen-section" class:wide={false} data-screen-section="Animation">
  <PropertySection title="Animation" icon={Film}>
      <PropertyCell label="Mode" span={4} hint="Dot-matrix animation played behind the zones/text. File = GIF/APNG or a sprite sheet; Preset = built-in effects.">
        <select class="val" value={display.animMode ?? 'off'} onchange={(event) => set('animMode', event.target.value)}>
          <option value="off">Off</option>
          <option value="file">File (GIF / sprite sheet)</option>
          <option value="preset">Preset</option>
        </select>
      </PropertyCell>
      {#if String(display.animMode ?? 'off') === 'file'}
        <PropertyCell label="File" span={4} hint="Animated GIF/APNG/WebP (decoded frame-by-frame), or one image holding sprite frames side-by-side.">
          <input class="val" type="file" accept="image/*" onchange={onPickAnim} />
        </PropertyCell>
        <PropertyCell label="Frames" span={1} compact hint="Sprite-sheet frame count (frames laid out horizontally). 0 = the file is an animated GIF/APNG.">
          <NumberCell label="Sheet frames" value={display.animFrames ?? 0} defaultValue={0} step={1} min={0} max={180} onchange={(value) => set('animFrames', Math.round(value))} />
        </PropertyCell>
        <PropertyCell label="FPS" span={1} compact hint="Sprite-sheet playback rate (animated files use their own frame timing).">
          <NumberCell label="Sheet FPS" value={display.animFps ?? 12} defaultValue={12} step={1} min={1} max={60} onchange={(value) => set('animFps', Math.round(value))} />
        </PropertyCell>
        <PropertyCell label="Loop" span={1} hint="Loop forever, or hold the last frame.">
          <PropertyToggle value={display.animLoop !== false} onchange={() => toggle('animLoop', true)} />
        </PropertyCell>
        {#if display.animSrc}
          <PropertyCell label="Clear" span={4} hint="Remove the animation file.">
            <button class="val add-field" type="button" onclick={() => set('animSrc', '')}>Clear animation</button>
          </PropertyCell>
        {/if}
      {/if}
      {#if String(display.animMode ?? 'off') === 'preset'}
        <PropertyCell label="Preset" span={2} hint="Built-in dot-matrix effect.">
          <select class="val" value={display.animPreset ?? 'wave'} onchange={(event) => set('animPreset', event.target.value)}>
            <option value="wave">Wave</option>
            <option value="scanner">Scanner</option>
            <option value="rain">Rain</option>
            <option value="starfield">Starfield</option>
            <option value="spinner">Spinner</option>
            <option value="plasma">Plasma</option>
          </select>
        </PropertyCell>
        <PropertyCell label="Speed" span={2} hint="Preset speed multiplier.">
          <PropertyScrub value={display.animSpeed ?? 1} step={0.1} min={0.1} max={5} defaultValue={1} onchange={(value) => set('animSpeed', value)} />
        </PropertyCell>
      {/if}
    </PropertySection>
  </div>
  {/if}
  {/if}

  {#if !dockGroup || dockGroup === 'appearance'}
  <div class="screen-section" class:wide={false} data-screen-section="Colour">
  <PropertySection title="Colour" icon={Palette}>
    <PropertyCell label="Screen colours" span={4} hint="Lit, unlit ghost, screen substrate, backlight wash, glass sheen. Click a swatch to edit it (with alpha) in the Colors tab.">
      <SwatchCluster swatches={[
        { key: 'litColour', label: 'Lit', value: display.litColour ?? 'FF2BE86A', target: { type: 'control', controlId: core?.id, path: 'Display.litColour' } },
        { key: 'unlitColour', label: 'Unlit', value: display.unlitColour ?? '242BE86A', target: { type: 'control', controlId: core?.id, path: 'Display.unlitColour' } },
        { key: 'screenColour', label: 'Screen', value: display.screenColour ?? 'FF06371C', target: { type: 'control', controlId: core?.id, path: 'Display.screenColour' } },
        { key: 'backlightColour', label: 'Backlt', value: display.backlightColour ?? 'FF0E5A2E', target: { type: 'control', controlId: core?.id, path: 'Display.backlightColour' } },
        { key: 'glassTint', label: 'Glass', value: display.glassTint ?? '14FFFFFF', target: { type: 'control', controlId: core?.id, path: 'Display.glassTint' } },
      ]} />
    </PropertyCell>
    <PropertyCell label="Reset" span={4} hint="Restore the default look (colours, brightness, ghost). Leaves layouts, zones and text untouched.">
      <button class="val add-field" type="button" onclick={() => resetAppearance()}>↺ Reset appearance</button>
    </PropertyCell>
  </PropertySection>
  </div>
  {/if}

  {#if !dockGroup || dockGroup === 'appearance'}
  <div class="screen-section" class:wide={false} data-screen-section="Lighting">
  <PropertySection title="Lighting" icon={Lamp} tools={dockGroup ? undefined : openLightingTab}>
    <PropertyCell label="Backlight" span={1} hint="Turn the backlight wash on or off.">
      <PropertyToggle value={display.backlightOn !== false} onchange={() => toggle('backlightOn', true)} />
    </PropertyCell>
    <PropertyCell label="Brightness" span={2} hint="Foreground intensity (0–100). Drag the track, type a value, or step with ▴▾.">
      <PropertyScrub value={display.brightness ?? 100} step={1} min={0} max={100} defaultValue={100} onchange={(value) => set('brightness', value)} />
    </PropertyCell>
    <PropertyCell label="Contrast" span={2} hint="LCD trim-pot feel — ghost/backlight strength (0–100). Drag, type, or step.">
      <PropertyScrub value={display.contrast ?? 55} step={1} min={0} max={100} defaultValue={55} onchange={(value) => set('contrast', value)} />
    </PropertyCell>
    <PropertyCell label="Bright Src" span={2} hint="Drive Brightness live from a slider/knob/number in preview (its range maps to 0–100).">
      <select class="val" value={display.brightnessSourceId ?? ''} onchange={(event) => set('brightnessSourceId', event.target.value)}>
        <option value="">None</option>
        {#each valueSources as src}
          <option value={src.id}>{src.name}</option>
        {/each}
      </select>
    </PropertyCell>
    <PropertyCell label="Backlt Src" span={2} hint="A control that switches the backlight live: on while it is on, or past halfway along its range.">
      <select class="val" value={display.backlightSourceId ?? ''} onchange={(event) => set('backlightSourceId', event.target.value)}>
        <option value="">None</option>
        {#each allSources as src}
          <option value={src.id}>{src.name}</option>
        {/each}
      </select>
    </PropertyCell>
    <PropertyCell label="Overlays" span={2} hint="Ghost dots, scanlines, cell grid, glass sheen. Hover a chip for its name; glass colour is under Colour ▸ Glass.">
      <FlagStrip
        flags={[
          { key: 'showGhost', title: 'Ghost dots — faint unlit cells behind the text', on: display.showGhost !== false, icon: Ghost },
          { key: 'showScanlines', title: 'Scanlines — horizontal scanline overlay', on: display.showScanlines === true, icon: ScanLine },
          { key: 'showGrid', title: 'Cell grid — faint pixel/cell grid lines', on: display.showGrid === true, icon: Grid3x3 },
          { key: 'showGlass', title: 'Glass sheen — diagonal reflection overlay', on: display.showGlass !== false, icon: Sparkles },
        ]}
        ontoggle={(key) => toggle(key, key === 'showGhost' || key === 'showGlass')}
      />
    </PropertyCell>
    {#if String(display.panelType ?? '') === 'character'}
      <PropertyCell label="Dot Matrix" span={1} hint="Render character glyphs as a dot grid for a dot-matrix LCD look.">
        <PropertyToggle value={display.dotMatrix === true} onchange={() => toggle('dotMatrix', false)} />
      </PropertyCell>
      <PropertyCell label="Dot Pitch" span={1} compact hint="Dot spacing in px (0 = auto from cell size).">
        <NumberCell label="Pitch" value={display.dotPitch ?? 0} defaultValue={0} step={1} min={0} max={20} onchange={(value) => set('dotPitch', Math.round(value))} />
      </PropertyCell>
    {/if}
    {#if String(display.panelType ?? '') !== 'segment'}
      <PropertyCell label="Dot Shape" span={2} hint="Round (LCD/OLED) or square (blockier) dots. Applies to dot-matrix and graphic mode.">
        <Segmented
          ariaLabel="Dot shape"
          value={display.dotShape ?? 'round'}
          options={[
            { value: 'round', label: 'Round' },
            { value: 'square', label: 'Square' },
          ]}
          onchange={(v) => set('dotShape', v)}
        />
      </PropertyCell>
    {/if}
  </PropertySection>
  </div>
  {/if}

  {#if !dockGroup || dockGroup === 'motion'}
  <div class="screen-section" class:wide={false} data-screen-section="Motion">
  <PropertySection title="Motion" icon={Play}>
    <PropertyCell label="Scroll" span={2} hint="Marquee a line that's longer than the column count.">
      <Segmented
        ariaLabel="Scroll direction"
        value={display.scroll ?? 'off'}
        options={[
          { value: 'off', label: 'Off' },
          { value: 'left', label: 'Left' },
          { value: 'right', label: 'Right' },
        ]}
        onchange={(v) => set('scroll', v)}
      />
    </PropertyCell>
    <PropertyCell label="Scroll Mode" span={2} hint="Loop wraps around; bounce ping-pongs back and forth.">
      <Segmented
        ariaLabel="Scroll mode"
        value={display.scrollMode ?? 'loop'}
        options={[
          { value: 'loop', label: 'Loop' },
          { value: 'bounce', label: 'Bounce' },
        ]}
        onchange={(v) => set('scrollMode', v)}
      />
    </PropertyCell>
    <PropertyCell label="Speed" span={2} hint="Scroll speed in characters per second.">
      <PropertyScrub value={display.scrollSpeed ?? 4} step={1} min={0} max={60} defaultValue={4} onchange={(value) => set('scrollSpeed', value)} />
    </PropertyCell>
    <PropertyCell label="Gap" span={1} compact hint="Blank characters between loop repeats.">
      <NumberCell label="Gap" value={display.scrollGap ?? 3} defaultValue={3} step={1} min={0} onchange={(value) => set('scrollGap', Math.round(value))} />
    </PropertyCell>
    <PropertyCell label="Repeat" span={1} compact hint="Number of times to scroll, then settle. 0 = loop forever.">
      <NumberCell label="Rep" value={display.scrollRepeat ?? 0} defaultValue={0} step={1} min={0} onchange={(value) => set('scrollRepeat', Math.round(value))} />
    </PropertyCell>
    <PropertyCell label="Blink" span={1} hint="Blink the lit text on and off.">
      <PropertyToggle value={display.blink === true} onchange={() => toggle('blink', false)} />
    </PropertyCell>
    <PropertyCell label="Blink Rate" span={1} compact hint="Time on, then off, in milliseconds.">
      <NumberCell label="Rate" value={display.blinkRate ?? 500} defaultValue={500} step={50} min={60} max={5000} onchange={(value) => set('blinkRate', value)} />
    </PropertyCell>
    <PropertyCell label="Cursor" span={2} hint="Show a cursor cell.">
      <select class="val" value={display.cursor ?? 'off'} onchange={(event) => set('cursor', event.target.value)}>
        <option value="off">Off</option>
        <option value="block">Block</option>
        <option value="underline">Underline</option>
      </select>
    </PropertyCell>
    <PropertyCell label="Cursor Blink" span={1} hint="Blink the cursor.">
      <PropertyToggle value={display.cursorBlink !== false} onchange={() => toggle('cursorBlink', true)} />
    </PropertyCell>
    <!-- Counted from 1, as ce.components.lcd.cursorAt counts them; stored from 0, as the renderer
         reads them. They said 0-based here, so the inspector's column 0 was a script's column 1. -->
    <PropertyCell label="Cursor Row" span={1} compact hint="Cursor row, counted from 1.">
      <NumberCell label="Row" value={(display.cursorRow ?? 0) + 1} defaultValue={1} step={1} min={1} max={display.rows ?? 2} onchange={(value) => set('cursorRow', Math.round(value) - 1)} />
    </PropertyCell>
    <PropertyCell label="Cursor Col" span={1} compact hint="Cursor column, counted from 1.">
      <NumberCell label="Col" value={(display.cursorCol ?? 0) + 1} defaultValue={1} step={1} min={1} max={display.cols ?? 16} onchange={(value) => set('cursorCol', Math.round(value) - 1)} />
    </PropertyCell>
  </PropertySection>
  </div>
  <!-- What plays in the screen itself, a cell at a time, in Preview and an exported plug-in
       (utils/lcdEffects.js). Each plays once, when something happens, inside the cells. -->
  <div class="screen-section" class:wide={false} data-screen-section="Screen effects">
  <PropertySection title="Screen effects" icon={Sparkles}>
    <PropertyCell label="Power" span={2} hint="As the panel opens: the backlight fading up and the rows coming on, a row of solid blocks (a self-test), a VFD warming, or a splash line typed and held.">
      <select class="val" value={display.powerOn ?? 'off'} onchange={(event) => set('powerOn', event.target.value)}>
        {#each POWER_EFFECTS as kind (kind)}<option value={kind}>{POWER_LABELS[kind]}</option>{/each}
      </select>
    </PropertyCell>
    {#if String(display.powerOn ?? 'off') === 'splash'}
      <PropertyCell label="Splash" span={2} hint="The boot splash's words, a | between rows. Empty: READY.">
        <input class="val" type="text" value={display.splashText ?? ''} placeholder="READY" onchange={(event) => set('splashText', event.target.value)} />
      </PropertyCell>
    {/if}
    <PropertyCell label="Change" span={2} hint="As its words change, in only the cells that changed: they roll, flash, are typed again, leave a fading ghost, or flicker through other glyphs. Typed and decoded changes wait for a value turned without stopping to settle.">
      <select class="val" value={display.changeEffect ?? 'off'} onchange={(event) => set('changeEffect', event.target.value)}>
        {#each CHANGE_EFFECTS as kind (kind)}<option value={kind}>{CHANGE_LABELS[kind]}</option>{/each}
      </select>
    </PropertyCell>
    <PropertyCell label="Page" span={2} hint="As its page changes, by a selector, an overlay or a soft key: wiped in a column at a time, slid in, blanked a moment, or dissolved.">
      <select class="val" value={display.pageEffect ?? 'off'} onchange={(event) => set('pageEffect', event.target.value)}>
        {#each PAGE_EFFECTS as kind (kind)}<option value={kind}>{PAGE_LABELS[kind]}</option>{/each}
      </select>
    </PropertyCell>
    <PropertyCell label="Dim After" span={1} compact hint="Seconds with nothing new on the screen before the backlight dims; anything new wakes it. 0 = never.">
      <NumberCell label="Idle s" value={display.idleDim ?? 0} defaultValue={0} step={1} min={0} max={600} onchange={(value) => set('idleDim', Math.max(0, Math.round(value)))} />
    </PropertyCell>
    <PropertyCell label="Dim To" span={1} compact hint="How bright the backlight dims to, in percent.">
      <NumberCell label="Level %" value={display.idleLevel ?? 30} defaultValue={30} step={5} min={0} max={100} onchange={(value) => set('idleLevel', Math.max(0, Math.min(100, Math.round(value))))} />
    </PropertyCell>
    <PropertyCell label="Message Flash" span={1} hint="The backlight flashes twice as an overlay page comes up, a SAVED or a MIDI RX.">
      <PropertyToggle value={display.messageFlash === true} onchange={() => toggle('messageFlash', false)} />
    </PropertyCell>
  </PropertySection>
  </div>
  {/if}

  {#if !dockGroup || dockGroup === 'screen'}
  <div class="screen-section" class:wide={false} data-screen-section="Layout">
  <PropertySection title="Layout" icon={Square}>
    <PropertyCell label="Padding" span={1} compact hint="Inset from the bezel to the screen (px).">
      <NumberCell label="Pad" value={display.padding ?? 10} defaultValue={10} step={1} min={0} onchange={(value) => set('padding', value)} />
    </PropertyCell>
    <PropertyCell label="Font Scale" span={2} hint="Relative glyph size.">
      <PropertyScrub value={display.fontScale ?? 1} step={0.05} min={0.3} max={3} defaultValue={1} onchange={(value) => set('fontScale', value)} />
    </PropertyCell>
    <PropertyCell label="Char Gap" span={1} compact hint="Extra spacing between characters (px).">
      <NumberCell label="Gap" value={display.charSpacing ?? 1} defaultValue={1} step={1} min={0} onchange={(value) => set('charSpacing', value)} />
    </PropertyCell>
    <PropertyCell label="Line Gap" span={1} compact hint="Extra spacing between rows (px).">
      <NumberCell label="Gap" value={display.lineSpacing ?? 3} defaultValue={3} step={1} min={0} onchange={(value) => set('lineSpacing', value)} />
    </PropertyCell>
  </PropertySection>
  </div>
  {/if}
  </div>
{/if}

<style>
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

  /* The inputs live inside PropertyCell (slotted content), so target them with a
     :global descendant selector under the hashed wrapper. color-scheme keeps the
     native select/number controls dark. !important guards against any inherited
     UA/theme rule so the fields never fall back to a white background. */
  .lcd-inspector {
    color-scheme: dark;
  }

  /* Fully global (neither part hash-scoped) so it matches every .val descendant
     regardless of whether Svelte hashed the element — including bare
     <input class="val"> / <select class="val"> that no scoped rule touches. */
  :global(.lcd-inspector .val) {
    width: 100%;
    box-sizing: border-box;
    background: #1A1A1A !important;
    border: 1px solid #333 !important;
    color: #DDD !important;
    border-radius: 4px;
    padding: 3px 6px;
    font-size: 12px;
  }

  :global(.lcd-inspector .val:focus-visible) {
    outline: 2px solid #5B9BD5;
    outline-offset: 1px;
    border-color: #5B9BD5 !important;
  }

  :global(.lcd-inspector .val option) {
    background: #1A1A1A;
    color: #DDD;
  }

  .field-row {
    display: flex;
    gap: 4px;
    align-items: center;
  }

  .field-row .num {
    width: 58px;
    flex: 0 0 auto;
  }

  /* Fixed-width shell around a NumberCell in rows/tables: the cell fills the
     span instead of flexing the column open. */
  .nc-wrap {
    display: flex;
  }

  .field-row .rm {
    width: 30px;
    flex: 0 0 auto;
    cursor: pointer;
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

  /* --- The glyph editor -------------------------------------------------------------- */

  .gl-strip {
    display: flex;
    flex-wrap: wrap;
    gap: 4px;
  }

  .gl-slot {
    position: relative;
    width: 26px;
    height: 38px;
    padding: 2px;
    border: 1px solid #3a3a3a;
    border-radius: 3px;
    background: #141414;
    cursor: pointer;
  }

  .gl-slot svg {
    width: 100%;
    height: 100%;
    fill: #2BE86A;
  }

  .gl-slot.sel {
    border-color: #5B9BD5;
    background: #16222e;
  }

  .gl-num {
    position: absolute;
    right: 2px;
    bottom: 0;
    font-size: 9px;
    color: #777;
    pointer-events: none;
  }

  .gl-edit {
    display: flex;
    gap: 10px;
    align-items: flex-start;
  }

  /* 5 wide, 8 tall — the shape of CGRAM, not a layout choice. */
  .gl-grid {
    display: grid;
    grid-template-columns: repeat(5, 1fr);
    gap: 1px;
    background: #333;
    border: 1px solid #333;
    width: fit-content;
  }

  .gl-px {
    width: 17px;
    height: 17px;
    padding: 0;
    border: none;
    background: #141414;
    cursor: pointer;
  }

  .gl-px.on { background: #2BE86A; }

  .gl-px:focus-visible {
    outline: 2px solid #5B9BD5;
    outline-offset: -2px;
  }

  .gl-tools {
    display: flex;
    flex-direction: column;
    gap: 4px;
  }

  .gl-nudge {
    display: flex;
    flex-direction: column;
    align-items: center;
    gap: 2px;
  }

  .gl-nudge-mid {
    display: flex;
    gap: 2px;
  }

  .gbtn {
    width: 24px;
    height: 20px;
    padding: 0;
    line-height: 1;
  }

  .gwide { width: 74px; }

  .gl-claim {
    display: flex;
    flex-wrap: wrap;
    gap: 3px;
    align-items: center;
  }

  .gl-claim-in {
    width: 40px;
    text-align: center;
  }

  /* NOT `.val`, unlike the buttons above it. The inspector's shared field style carries
     `background`, `border` and `color` as !important — which is right for a form field and fatal
     for a button whose whole job is to show two states. These are a palette, not a field, so they
     are styled here in full and the shared rule never sees them. */
  .gl-ch {
    width: 30px;
    padding: 3px 0;
    text-align: center;
    font-size: 10px;
    background: #1A1A1A;
    border: 1px solid #333;
    border-radius: 4px;
    color: #DDD;
    cursor: pointer;
  }

  /* Which character THIS slot draws. Filled rather than outlined: the amber hairline below marks
     the ones another slot has, and two outline states side by side are one too many to read. */
  .gl-ch.sel {
    border-color: #5B9BD5;
    background: #2f6fa8;
    color: #fff;
  }

  .gl-ch:focus-visible {
    outline: 2px solid #5B9BD5;
    outline-offset: 1px;
  }

  /* Somebody else already draws this character. Not an error — the later slot wins — and after a
     Bar set that is true of seven of the eight, so it is a hairline rather than a warning colour:
     enough to notice while picking, not enough to read as a fault. */
  .gl-ch.taken { border-bottom-color: #8a5c26; }

  .hint-note {
    font-size: 11px;
    color: #8a8a8a;
  }

  .zone-head,
  .zone-cell {
    grid-column: span 4;
    display: flex;
    flex-wrap: nowrap;
    gap: 3px;
    align-items: center;
  }

  .zone-head {
    padding-bottom: 2px;
    border-bottom: 1px solid #333;
  }

  .zone-head span {
    font-size: 10px;
    font-weight: 600;
    text-transform: uppercase;
    letter-spacing: 0.03em;
    color: #8a8a8a;
    text-align: center;
    box-sizing: border-box;
  }

  .zone-head .zsel { text-align: left; }

  .zone-num {
    flex: 0 0 auto;
    min-width: 26px;
    text-align: center;
    font-size: 11px;
    font-weight: 600;
    color: #8a8a8a;
  }

  .zone-head .zn,
  .zone-cell .zn {
    width: 42px;
    flex: 0 0 auto;
    text-align: center;
  }

  /* The name a script reaches the zone by. */
  .zone-head .zname,
  .zone-cell .zname {
    width: 64px;
    flex: 0 0 auto;
  }

  .zone-head .zname { text-align: left; }

  .zone-head .zn2,
  .zone-cell .zn2 {
    width: 44px;
    flex: 0 0 auto;
  }

  /* Reserved empty slot so the Kind/Radix boxes appearing don't reflow the row. */
  .zone-cell .zspacer {
    visibility: hidden;
  }

  /* Expanded per-zone extras (prefix/suffix/precision/label/visible/order). */
  .zone-extra {
    grid-column: span 4;
    display: flex;
    flex-wrap: wrap;
    gap: 3px;
    align-items: center;
    padding: 3px 0 5px 26px;
    border-bottom: 1px solid #2a2a2a;
  }

  .zx-lab {
    flex: 0 0 auto;
    font-size: 10px;
    text-transform: uppercase;
    color: #8a8a8a;
  }

  .zone-extra .zn {
    width: 42px;
    flex: 0 0 auto;
    text-align: center;
  }

  .zone-extra .zn2 {
    width: 54px;
    flex: 0 0 auto;
  }

  .zone-extra .ztext {
    flex: 1 1 70px;
    min-width: 50px;
    max-width: 180px;
  }

  .zone-extra .rm,
  .zone-cell .zopen {
    flex: 0 0 auto;
    width: 26px;
    padding-left: 0;
    padding-right: 0;
    text-align: center;
    cursor: pointer;
  }

  .zone-extra .rm:disabled {
    opacity: 0.4;
    cursor: default;
  }

  .zone-cell .zopen {
    background: #094771;
    color: #ddd;
  }

  .zone-head .zsel,
  .zone-cell .zsel {
    flex: 1 1 78px;
    min-width: 60px;
    max-width: 130px;
  }

  .zone-cell .ztext {
    flex: 1 1 90px;
    min-width: 70px;
  }

  .zone-head .rm,
  .zone-cell .rm {
    width: 26px;
    flex: 0 0 auto;
    margin-left: auto;
    padding-left: 0;
    padding-right: 0;
    text-align: center;
  }

  .zone-cell .rm {
    cursor: pointer;
  }
</style>
