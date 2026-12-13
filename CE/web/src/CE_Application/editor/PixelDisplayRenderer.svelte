<script>
  // PixelDisplay — a free-pixel dot-matrix surface (OLED/GLCD style). Unlike the
  // LCD's character/segment grids, everything here is pixel-addressed: elements
  // live at (x, y, w, h) on a pixelsW × pixelsH grid. Text elements rasterise at
  // their position with a per-element font height; widget elements (bars,
  // sliders, needle) fill their rect; an animation layer plays behind.
  import { onDestroy, untrack } from 'svelte';
  import LcdGraphicCanvas from './LcdGraphicCanvas.svelte';
  import { resolveZoneContent, infoFraction, WIDGET_ZONE_KINDS, resolveActiveLayoutId, findLayout, zoneScrollWindow } from '../utils/lcdZones.js';
  import { pixelTextMetrics, ICON_GLYPHS } from '../utils/pixelFont.js';
  import { lcdDesignLayoutIds } from '../stores/lcdDesignLayout.js';
  import { pixelElementSelection, pixelSelectionKey, pixelElementId, selectPixelElement } from '../stores/pixelElementSelection.js';
  import { updateControlProperty } from '../stores/controls.js';
  import { hostWindowShown } from '../stores/hostWindow.js';
  import {
    DOT_PAGE_EFFECTS, arrivalAt, arrivalDuration, arrives, pixelEffectsOf, pixelTestLevel,
    pixelTestReading, powerDuration, splashLayout, FLASH_MS,
  } from '../utils/pixelEffects.js';

  // `live`: drawn in Preview or an exported plug-in, where its Screen effects play (never on the
  // editor's canvas, and not at all under reduced motion).
  let { control = null, allControls = [], width = 0, height = 0, editable = false, scale = 1, live = false } = $props();

  // Pixel-only widget kinds: the LCD's zone widgets plus the synthesized
  // waveform and the scope trace (which have no character fallback).
  const PIXEL_WIDGET_KINDS = new Set([...WIDGET_ZONE_KINDS, 'wave', 'scope', 'adsr']);

  let pixel = $derived(control?._children?.Pixel ?? null);
  let coreId = $derived(String(control?._children?.Core?.id ?? ''));

  // Settings that reach every element at once (the Elements presets): each element's own still works.
  let scrollAll = $derived(pixel?.scrollAll === true);
  let blinkAll = $derived(pixel?.blinkAll === true);
  let smoothAll = $derived(pixel?.smoothAll === true);
  let peakAll = $derived(pixel?.peakAll === true);
  const blinks = (el) => el?.blink === true || blinkAll;
  const scrolls = (el) => el?.scroll === true || scrollAll;

  // The Screen effects (utils/pixelEffects.js): what the canvas plays on the dots, and what plays here
  // on the elements (their arrivals) and over the screen (the backlight dimming and flashing, a
  // refresh band).
  let fxLive = $derived(live && !prefersReducedMotion());
  let fx = $derived(fxLive ? pixelEffectsOf(pixel ?? {}) : null);
  // A test signal stands in for what an element has nothing behind it to show, in Preview only: the
  // preview surface sets __testSignal (never in an exported plug-in).
  let testKind = $derived(pixel?.__testSignal === true ? String(pixel?.testSignal ?? '') : '');
  const TEST_WORD_KINDS = new Set(['value', 'pct', 'midiValue', 'note']);

  function numberOr(value, fallback = 0) {
    const numeric = Number(value);
    return Number.isFinite(numeric) ? numeric : fallback;
  }

  function clamp(value, min, max) {
    return Math.max(min, Math.min(max, value));
  }

  // Current wall-clock time, formatted for a 'clock' element.
  function formatClock(fmt) {
    const two = (n) => String(n).padStart(2, '0');
    const d = new Date();
    const h24 = d.getHours(); const m = d.getMinutes(); const s = d.getSeconds();
    const h12 = ((h24 + 11) % 12) + 1;
    switch (String(fmt ?? 'hm')) {
      case 'hms': return `${two(h24)}:${two(m)}:${two(s)}`;
      case 'hm12': return `${h12}:${two(m)}`;
      case 'hms12': return `${h12}:${two(m)}:${two(s)}`;
      case 'date': return `${d.getFullYear()}-${two(d.getMonth() + 1)}-${two(d.getDate())}`;
      case 'hm':
      default: return `${two(h24)}:${two(m)}`;
    }
  }

  // Word-wrap a string to at most `maxChars` per line, honouring explicit
  // newlines and hard-breaking any single word longer than the line.
  function wrapText(str, maxChars) {
    const out = [];
    for (const rawLine of String(str ?? '').split('\n')) {
      if (maxChars <= 0) { out.push(rawLine); continue; }
      let cur = '';
      for (const word of rawLine.split(' ')) {
        if (cur === '') cur = word;
        else if ((cur + ' ' + word).length <= maxChars) cur += ' ' + word;
        else { out.push(cur); cur = word; }
        while (cur.length > maxChars) { out.push(cur.slice(0, maxChars)); cur = cur.slice(maxChars); }
      }
      out.push(cur);
    }
    return out.length ? out : [''];
  }

  // AARRGGBB / RRGGBB hex → css rgba().
  function cssColour(value, fallback = 'transparent') {
    const raw = String(value ?? '').trim();
    if (/^[0-9a-f]{8}$/i.test(raw)) {
      const a = parseInt(raw.slice(0, 2), 16) / 255;
      const r = parseInt(raw.slice(2, 4), 16);
      const g = parseInt(raw.slice(4, 6), 16);
      const b = parseInt(raw.slice(6, 8), 16);
      return `rgba(${r}, ${g}, ${b}, ${a.toFixed(3)})`;
    }
    if (/^[0-9a-f]{6}$/i.test(raw)) return `#${raw}`;
    return raw || fallback;
  }

  let pixW = $derived(Math.max(8, Math.round(numberOr(pixel?.pixelsW, 128))));
  let pixH = $derived(Math.max(8, Math.round(numberOr(pixel?.pixelsH, 64))));
  let padding = $derived(Math.max(0, numberOr(pixel?.padding, 8)));
  let brightness = $derived(clamp(numberOr(pixel?.brightness, 100), 0, 100) / 100);
  let contrast = $derived(clamp(numberOr(pixel?.contrast, 55), 0, 100) / 100);

  let litCss = $derived(cssColour(pixel?.litColour ?? 'FFF2F2F2', '#F2F2F2'));
  let unlitCss = $derived(cssColour(pixel?.unlitColour ?? '14FFFFFF', 'rgba(255,255,255,0.08)'));
  let screenCss = $derived(cssColour(pixel?.screenColour ?? 'FF000000', '#000'));
  let backlightCss = $derived(cssColour(pixel?.backlightColour ?? '00000000', 'transparent'));
  let glassTintCss = $derived(cssColour(pixel?.glassTint ?? '14FFFFFF', 'rgba(255,255,255,0.08)'));

  let screenW = $derived(Math.max(1, numberOr(width, 0) - padding * 2));
  let screenH = $derived(Math.max(1, numberOr(height, 0) - padding * 2));

  let backlightOn = $derived(pixel?.backlightOn !== false);
  let showGhost = $derived(pixel?.showGhost !== false);
  let showScanlines = $derived(pixel?.showScanlines === true);
  let showGlass = $derived(pixel?.showGlass !== false);
  let dotShape = $derived(String(pixel?.dotShape ?? 'round').trim().toLowerCase());

  // One index build per controls-array change. A PixelDisplay can ask for up to nine sources per
  // element; scanning a thousand-control panel for every one made an animated display do O(E×C)
  // lookup work before it drew a single dot.
  let controlsById = $derived.by(() => {
    const index = new Map();
    for (const candidate of (Array.isArray(allControls) ? allControls : [])) {
      const id = String(candidate?._children?.Core?.id ?? '');
      if (id) index.set(id, candidate);
    }
    return index;
  });

  // Live info about a source: preview-injected (__live), else static defaults.
  function controlInfo(sourceId) {
    const id = String(sourceId ?? '');
    if (!id) return null;
    // '@edit' resolves to this screen's own editable buffer (Pixel.editText).
    if (id === '@edit') {
      return { present: true, name: '', value: 0, min: 0, max: 0, text: String(pixel?.editText ?? ''), on: false };
    }
    const live = pixel?.__live?.[id];
    const ctrl = controlsById.get(id);
    if (!live && !ctrl) return null;
    const behavior = ctrl?._children?.Behavior ?? null;
    const min = live?.min ?? numberOr(behavior?.min, 0);
    const max = live?.max ?? numberOr(behavior?.max, 127);
    const fallbackValue = numberOr(behavior?.defaultValue ?? behavior?.defaultStartValue, min);
    return {
      present: live?.present !== false,
      name: String(live?.name ?? ctrl?._children?.Core?.name ?? id),
      value: numberOr(live?.value, fallbackValue),
      min,
      max,
      text: String(live?.text ?? ctrl?._children?.Text?.content ?? ''),
      on: live?.on === true,
    };
  }

  /** What an element shows: its source, or with none behind it the test signal's reading. */
  function elementInfo(el, index) {
    const info = controlInfo(String(el?.sourceId ?? ''));
    if (info || !testKind || el?.sourceId || !TEST_WORD_KINDS.has(String(el?.kind ?? ''))) return info;
    void frameTime;
    return { present: true, name: 'Test', value: pixelTestReading(testKind, frameTime, index), min: 0, max: 127, text: '', on: false };
  }
  /** A widget's level with nothing behind it: the test signal's, else nothing. */
  function testFraction(index) {
    if (!testKind) return null;
    void frameTime;
    return pixelTestLevel(testKind, frameTime, index);
  }

  // Layouts/pages: when layouts exist, the active layout's elements replace the
  // flat list. Active = preview-injected (__page), else the inspector's design
  // selection (transient store), else the Pages default.
  let layouts = $derived(Array.isArray(pixel?.layouts) ? pixel.layouts : []);
  let hasLayouts = $derived(layouts.length > 0);
  let activeLayoutId = $derived.by(() => {
    if (!hasLayouts) return '';
    const injected = pixel?.__page?.activeLayoutId;
    if (injected) return String(injected);
    const design = String($lcdDesignLayoutIds[coreId] ?? '');
    if (design && findLayout(layouts, design)) return design;
    return resolveActiveLayoutId(pixel?.pages ?? {}, layouts, {});
  });
  let elements = $derived.by(() => {
    if (hasLayouts) {
      const layout = findLayout(layouts, activeLayoutId);
      return Array.isArray(layout?.elements) ? layout.elements : [];
    }
    return Array.isArray(pixel?.elements) ? pixel.elements : [];
  });

  // Text elements → pixel-positioned strings for the canvas. Widget elements
  // with a label get a small caption drawn under the widget (above it when the
  // widget sits at the bottom edge).
  const WIDGET_LABEL_H = 7;
  let texts = $derived.by(() => {
    const out = [];
    for (const [index, el] of elements.entries()) {
      const kind = String(el?.kind ?? '');
      if (el?.visible === false || !kind) continue;
      if (blinks(el) && !blinkPhase) continue; // blink: hidden on the off half
      const come = arrivalFor(index, el);
      if (come?.hidden) continue;
      const key = String(el?.id ?? `#${index}`);
      if (PIXEL_WIDGET_KINDS.has(kind)) {
        const label = String(el?.label ?? '').trim();
        if (!label) continue;
        const x = Math.round(numberOr(el?.x, 0)) + (come?.dx ?? 0);
        const y = Math.round(numberOr(el?.y, 0)) + (come?.dy ?? 0);
        const w = Math.max(1, Math.round(numberOr(el?.w, 10)));
        const h = Math.max(1, Math.round(numberOr(el?.h, 10)));
        const below = y + h + 1;
        out.push({
          x,
          y: below + WIDGET_LABEL_H <= pixH ? below : Math.max(0, y - WIDGET_LABEL_H - 1),
          w,
          h: WIDGET_LABEL_H,
          align: 'center',
          content: label,
          colour: el?.colour ? cssColour(el.colour) : '',
          key: `${key}:label`,
        });
        continue;
      }
      // Icon element: content is the picked glyph char (no source).
      // Clock element: current wall-clock time (ticks via the rAF clock).
      let content;
      if (kind === 'icon') {
        content = ICON_GLYPHS[String(el?.icon ?? 'play')] ?? '';
      } else if (kind === 'clock') {
        void frameTime; // re-derive each frame so the time advances
        content = formatClock(el?.clockFormat);
      } else {
        const info = elementInfo(el, index);
        // Reuse the zone content engine (element kinds mirror zone show kinds).
        content = resolveZoneContent({ ...el, show: kind }, info, 16);
      }
      if (content === '') continue;
      const elX = Math.round(numberOr(el?.x, 0)) + (come?.dx ?? 0);
      const elY = Math.round(numberOr(el?.y, 0)) + (come?.dy ?? 0);
      const boxW = Math.max(0, Math.round(numberOr(el?.w, 0)));
      const elH = Math.max(3, Math.round(numberOr(el?.h, 8)));
      const colour = el?.colour ? cssColour(el.colour) : '';
      const metrics = pixelTextMetrics(el, pixel?.customFont);
      const align = String(el?.align ?? 'left');

      // Word-wrap into stacked lines (honours explicit \n too). Takes precedence
      // over marquee; each wrapped line is its own text entry.
      if (el?.wrap === true && boxW > 0) {
        const charsPerLine = Math.max(1, Math.floor((boxW + metrics.scale) / metrics.advance));
        const lineH = metrics.height + 1;
        wrapText(content, charsPerLine).forEach((ln, li) => {
          const ly = elY + li * lineH;
          if (ly < pixH) out.push({ x: elX, y: ly, w: boxW, h: elH, align, content: ln, colour, font: String(el?.font ?? ''), key: `${key}:${li}`, still: editActive });
        });
        continue;
      }

      // Marquee: when the text overflows its W box, scroll a window across it
      // rather than clipping. Reads the rAF clock only when scroll is on, so
      // static text elements don't recompute every frame.
      let marquee = false;
      if (scrolls(el) && boxW > 0) {
        const fit = Math.floor((boxW + metrics.scale) / metrics.advance);
        if (fit > 0 && content.length > fit) {
          const elapsed = Math.floor((frameTime / 1000) * 3); // ~3 chars/sec
          content = zoneScrollWindow(content, fit, elapsed);
          marquee = true;
        }
      }
      // `still`: a line that scrolls, or a name being edited, plays no change effect.
      out.push({ x: elX, y: elY, w: boxW, h: elH, align, content, colour, font: String(el?.font ?? ''), key: `${key}:0`, still: marquee || editActive });
    }
    return out;
  });

  // Freehand pixel-art (kind 'bitmap') → bitmap descriptors for the canvas.
  let bitmaps = $derived.by(() => {
    const out = [];
    for (const [index, el] of elements.entries()) {
      if (el?.visible === false || String(el?.kind ?? '') !== 'bitmap') continue;
      if (blinks(el) && !blinkPhase) continue;
      const come = arrivalFor(index, el);
      if (come?.hidden) continue;
      out.push({
        x: Math.round(numberOr(el?.x, 0)) + (come?.dx ?? 0),
        y: Math.round(numberOr(el?.y, 0)) + (come?.dy ?? 0),
        w: Math.max(1, Math.round(numberOr(el?.w, 8))),
        h: Math.max(1, Math.round(numberOr(el?.h, 8))),
        bits: String(el?.bits ?? ''),
        colour: el?.colour ? cssColour(el.colour) : '',
      });
    }
    return out;
  });

  // Widget elements → pixel-rect widgets for the canvas.
  let pixelWidgets = $derived.by(() => {
    const out = [];
    for (const [index, el] of elements.entries()) {
      const kind = String(el?.kind ?? '');
      if (el?.visible === false || !PIXEL_WIDGET_KINDS.has(kind)) continue;
      if (blinks(el) && !blinkPhase) continue;
      const come = arrivalFor(index, el);
      if (come?.hidden) continue;
      const info = controlInfo(String(el?.sourceId ?? ''));
      const test = info ? null : testFraction(index);
      const cutInfo = kind === 'wave' ? controlInfo(String(el?.cutoffSourceId ?? '')) : null;
      const resInfo = kind === 'wave' ? controlInfo(String(el?.resoSourceId ?? '')) : null;
      const lfoInfo = kind === 'wave' ? controlInfo(String(el?.lfoSourceId ?? '')) : null;
      const freqInfo = kind === 'wave' ? controlInfo(String(el?.freqSourceId ?? '')) : null;
      const attInfo = kind === 'adsr' ? controlInfo(String(el?.attackSourceId ?? '')) : null;
      const decInfo = kind === 'adsr' ? controlInfo(String(el?.decaySourceId ?? '')) : null;
      const susInfo = kind === 'adsr' ? controlInfo(String(el?.sustainSourceId ?? '')) : null;
      const relInfo = kind === 'adsr' ? controlInfo(String(el?.releaseSourceId ?? '')) : null;
      out.push({
        id: String(el?.id ?? ''),
        kind,
        px: true,
        x: Math.round(numberOr(el?.x, 0)) + (come?.dx ?? 0),
        y: Math.round(numberOr(el?.y, 0)) + (come?.dy ?? 0),
        w: Math.max(1, Math.round(numberOr(el?.w, 10))),
        h: Math.max(1, Math.round(numberOr(el?.h, 10))),
        frac: info ? infoFraction(info) : (test ?? 0),
        frame: el?.frame === true,
        ticks: el?.ticks === true,
        peakHold: el?.peakHold === true || peakAll,
        smooth: el?.smooth === true || smoothAll,
        colour: el?.colour ? cssColour(el.colour) : '',
        meterColours: el?.meterColours === true,
        gradient: el?.gradient === true,
        // wave: synthesized waveform driven by MIDI values (no audio needed)
        shape: String(el?.waveShape ?? 'saw'),
        cycles: Math.max(0.25, numberOr(el?.waveCycles, 2)),
        speed: numberOr(el?.waveSpeed, 1),
        lfoDepth: Math.max(0, Math.min(1, numberOr(el?.waveDepth, 0.5))),
        // Bound → the source drives amplitude; unbound → a steady idle amplitude
        // (not full-scale, so "no source" reads differently from "source at max").
        amp: kind === 'wave' ? (info ? infoFraction(info) : (test ?? 0.7)) : undefined,
        cutoff: cutInfo ? infoFraction(cutInfo) : null,
        reso: resInfo ? infoFraction(resInfo) : 0,
        lfoRate: lfoInfo ? 0.3 + infoFraction(lfoInfo) * 7 : 0,
        freqMul: freqInfo ? 0.5 + infoFraction(freqInfo) * 1.5 : 1,
        // scope: rolling history window
        secs: Math.max(0.25, numberOr(el?.scopeSecs, 3)),
        fill: el?.scopeFill === true,
        // adsr: envelope curve from four sources
        att: attInfo ? infoFraction(attInfo) : null,
        dec: decInfo ? infoFraction(decInfo) : null,
        sus: susInfo ? infoFraction(susInfo) : null,
        rel: relInfo ? infoFraction(relInfo) : null,
      });
    }
    return out;
  });

  // --- Design-mode element dragging ---
  // Handles overlay each element on the screen (when the control is selected in
  // design mode) and drag writes the element's x/y back in grid pixels.
  let dragEl = $state(null); // { i, cx, cy, x, y }
  let resizeEl = $state(null); // { i, cx, cy, w, h }
  let selectedElementId = $derived($pixelElementSelection.get(pixelSelectionKey(coreId, activeLayoutId)));

  function elementPathPrefix(i) {
    if (hasLayouts) {
      const li = layouts.findIndex((l) => String(l?.id ?? '') === String(activeLayoutId));
      if (li < 0) return '';
      return `Pixel.layouts.${li}.elements.${i}`;
    }
    return `Pixel.elements.${i}`;
  }

  let overlayBoxes = $derived.by(() => {
    if (!editable) return [];
    const sx = screenW / pixW;
    const sy = screenH / pixH;
    const out = [];
    elements.forEach((el, i) => {
      if (el?.visible === false) return;
      const kind = String(el?.kind ?? '');
      const isText = !PIXEL_WIDGET_KINDS.has(kind) && kind !== 'anim' && kind !== 'bitmap';
      const h = Math.max(isText ? 3 : 1, Math.round(numberOr(el?.h, kind === 'anim' ? 16 : 8)));
      let w = Math.max(0, Math.round(numberOr(el?.w, kind === 'anim' ? 32 : kind === 'bitmap' ? 8 : 0)));
      const auto = isText && w <= 0;
      if (auto) {
        const content = kind === 'icon' ? ICON_GLYPHS[String(el?.icon ?? 'play')] ?? ''
          : kind === 'clock' ? formatClock(el?.clockFormat)
          : resolveZoneContent({ ...el, show: kind }, controlInfo(String(el?.sourceId ?? '')), 16);
        const metrics = pixelTextMetrics(el, pixel?.customFont);
        w = Math.max(1, String(content).length * metrics.advance - metrics.scale);
      }
      out.push({
        i,
        id: pixelElementId(el, i),
        w, h, auto,
        left: numberOr(el?.x, 0) * sx,
        top: numberOr(el?.y, 0) * sy,
        width: Math.max(1, w * sx),
        height: Math.max(1, h * sy),
      });
    });
    return out;
  });

  function startElementDrag(box, event) {
    if (event.button !== 0) return;
    event.stopPropagation();
    event.preventDefault();
    const el = elements[box.i];
    if (!el) return;
    endElementDrag();
    selectPixelElement(coreId, activeLayoutId, pixelElementId(el, box.i));
    // Grouped elements move together: capture every member's start position.
    const group = String(el.group ?? '').trim();
    const members = elements
      .map((e, idx) => ({ idx, e }))
      .filter(({ e, idx }) => idx === box.i || (group && String(e?.group ?? '').trim() === group))
      .map(({ idx, e }) => ({ idx, x: numberOr(e.x, 0), y: numberOr(e.y, 0) }));
    dragEl = { i: box.i, cx: event.clientX, cy: event.clientY, x: numberOr(el.x, 0), y: numberOr(el.y, 0), members };
    window.addEventListener('mousemove', onElementDragMove);
    window.addEventListener('mouseup', endElementDrag);
    window.addEventListener('blur', endElementDrag);
  }

  function onElementDragMove(event) {
    if (!dragEl) return;
    const s = Math.max(0.01, Number(scale) || 1);
    const gx = (event.clientX - dragEl.cx) / s / (screenW / pixW);
    const gy = (event.clientY - dragEl.cy) / s / (screenH / pixH);
    if (!coreId) return;
    // Optional snap-to-grid (Pixel.snapGrid, in grid pixels; 0 = free).
    const step = Math.max(0, Math.round(numberOr(pixel?.snapGrid, 0)));
    const snap = (v) => (step > 1 ? Math.round(v / step) * step : Math.round(v));
    for (const m of (dragEl.members ?? [{ idx: dragEl.i, x: dragEl.x, y: dragEl.y }])) {
      const el = elements[m.idx];
      const prefix = elementPathPrefix(m.idx);
      if (!el || !prefix) continue;
      const w = Math.min(pixW, Math.max(1, Math.round(numberOr(el.w, 1))));
      const h = Math.min(pixH, Math.max(1, Math.round(numberOr(el.h, 8))));
      const nx = snap(clamp(m.x + gx, 0, Math.max(0, pixW - w)));
      const ny = snap(clamp(m.y + gy, 0, Math.max(0, pixH - h)));
      if (nx !== numberOr(el.x, 0)) updateControlProperty(coreId, `${prefix}.x`, nx);
      if (ny !== numberOr(el.y, 0)) updateControlProperty(coreId, `${prefix}.y`, ny);
    }
  }

  function endElementDrag() {
    dragEl = null;
    if (typeof window !== 'undefined') {
      window.removeEventListener('mousemove', onElementDragMove);
      window.removeEventListener('mouseup', endElementDrag);
      window.removeEventListener('blur', endElementDrag);
    }
  }

  // SE-corner resize: drags the element's width/height (grid px), snapped to the
  // same step as moves and clamped so the element stays on screen.
  function startElementResize(box, event) {
    if (event.button !== 0) return;
    event.stopPropagation();
    event.preventDefault();
    const el = elements[box.i];
    if (!el) return;
    endElementResize();
    selectPixelElement(coreId, activeLayoutId, pixelElementId(el, box.i));
    const defW = String(el?.kind) === 'anim' ? 32 : Math.max(4, Math.round(numberOr(el?.w, 10)));
    const defH = String(el?.kind) === 'anim' ? 16 : Math.max(3, Math.round(numberOr(el?.h, 8)));
    resizeEl = { i: box.i, cx: event.clientX, cy: event.clientY, w: numberOr(el.w, defW), h: numberOr(el.h, defH) };
    window.addEventListener('mousemove', onElementResizeMove);
    window.addEventListener('mouseup', endElementResize);
    window.addEventListener('blur', endElementResize);
  }

  function onElementResizeMove(event) {
    if (!resizeEl) return;
    const s = Math.max(0.01, Number(scale) || 1);
    const dw = (event.clientX - resizeEl.cx) / s / (screenW / pixW);
    const dh = (event.clientY - resizeEl.cy) / s / (screenH / pixH);
    const el = elements[resizeEl.i];
    const prefix = elementPathPrefix(resizeEl.i);
    if (!el || !prefix || !coreId) return;
    const x = Math.round(numberOr(el.x, 0));
    const y = Math.round(numberOr(el.y, 0));
    const step = Math.max(0, Math.round(numberOr(pixel?.snapGrid, 0)));
    const snap = (v) => (step > 1 ? Math.round(v / step) * step : Math.round(v));
    const nw = Math.max(1, snap(clamp(resizeEl.w + dw, 1, pixW - x)));
    const nh = Math.max(1, snap(clamp(resizeEl.h + dh, 1, pixH - y)));
    if (nw !== numberOr(el.w, -1)) updateControlProperty(coreId, `${prefix}.w`, nw);
    if (nh !== numberOr(el.h, -1)) updateControlProperty(coreId, `${prefix}.h`, nh);
  }

  function endElementResize() {
    resizeEl = null;
    if (typeof window !== 'undefined') {
      window.removeEventListener('mousemove', onElementResizeMove);
      window.removeEventListener('mouseup', endElementResize);
      window.removeEventListener('blur', endElementResize);
    }
  }

  onDestroy(() => { endElementDrag(); endElementResize(); });

  // Placeable animation elements (kind 'anim'): their own rect + source, part
  // of the layout — so switching layouts switches animations.
  let animElements = $derived.by(() => {
    const out = [];
    for (const [index, el] of elements.entries()) {
      if (el?.visible === false || String(el?.kind ?? '') !== 'anim') continue;
      const come = arrivalFor(index, el);
      out.push({
        id: String(el?.id ?? ''),
        // Keep the authored descriptor in the list during the blink-off half so the canvas does
        // not interpret temporary invisibility as removal and discard its decoded frame cache.
        visibleNow: (!blinks(el) || blinkPhase) && !come?.hidden,
        x: Math.round(numberOr(el?.x, 0)) + (come?.dx ?? 0),
        y: Math.round(numberOr(el?.y, 0)) + (come?.dy ?? 0),
        w: Math.max(4, Math.round(numberOr(el?.w, 32))),
        h: Math.max(4, Math.round(numberOr(el?.h, 16))),
        mode: String(el?.animMode ?? (el?.animSrc ? 'file' : 'preset')),
        src: String(el?.animSrc ?? ''),
        frames: Math.max(0, Math.round(numberOr(el?.animFrames, 0))),
        spriteCols: Math.max(0, Math.round(numberOr(el?.animSpriteCols, 0))),
        fps: Math.max(1, numberOr(el?.animFps, 12)),
        loop: el?.animLoop !== false,
        preset: String(el?.animPreset ?? 'wave'),
        speed: Math.max(0.05, numberOr(el?.animSpeed, 1)),
        colour: el?.colour ? cssColour(el.colour) : '',
        colourful: el?.animColour === true,
      });
    }
    return out;
  });

  // Layout transition: when the active layout changes, fade/slide the new
  // content in via a CSS transition on the screen wrapper (browser-timed, so it
  // works even when the render loop is otherwise idle).
  let screenWrap = $state(null);
  let lastTransLayout = '';
  $effect(() => {
    const id = activeLayoutId;
    const kind = String(pixel?.layoutTransition ?? 'none');
    const ms = Math.max(0, Math.round(numberOr(pixel?.transitionMs, 250)));
    const el = screenWrap;
    if (!el) { lastTransLayout = id; return; }
    if (id === lastTransLayout) return;
    const first = lastTransLayout === '';
    lastTransLayout = id;
    if (first || (kind !== 'fade' && kind !== 'slide') || ms === 0 || (fx && fx.page !== 'off')) return;
    untrack(() => {
      el.style.transition = 'none';
      el.style.opacity = '0';
      if (kind === 'slide') el.style.transform = 'translateX(10%)';
      // Force reflow so the from-state applies before the transition.
      void el.offsetWidth;
      el.style.transition = `opacity ${ms}ms ease, transform ${ms}ms ease`;
      el.style.opacity = '1';
      el.style.transform = 'translateX(0)';
    });
  });

  // rAF clock for animations and widget ballistics. Unseen (stores/hostWindow.js) it stands still
  // and nothing redraws; it keeps counting, so shown again the display is where it would have been.
  let frameTime = $state(0);
  let hostShown = true;
  onDestroy(hostWindowShown.subscribe((shown) => { hostShown = shown !== false; }));
  let animMode = $derived(String(pixel?.animMode ?? 'off').trim().toLowerCase());
  // Visibility during a blink must not stop/restart the clock driving it.
  let animActive = $derived(animMode !== 'off' || elements.some((e) => e?.kind === 'anim' && e?.visible !== false));
  // Blink hides a widget for half a second; it does not remove its animation. Derive the clock
  // requirement from authored elements so the off half cannot stop/restart rAF and reset phase.
  let widgetMotion = $derived(elements.some((el) => {
    const kind = String(el?.kind ?? '');
    return el?.visible !== false && PIXEL_WIDGET_KINDS.has(kind)
      && (el?.smooth === true || el?.peakHold === true || smoothAll || peakAll || kind === 'wave' || kind === 'scope');
  }) || (!!testKind && elements.some((el) => el?.visible !== false && !el?.sourceId
    && (PIXEL_WIDGET_KINDS.has(String(el?.kind ?? '')) || TEST_WORD_KINDS.has(String(el?.kind ?? ''))))));
  let editActive = $derived(pixel?.__edit?.active === true);
  let clockActive = $derived(elements.some((e) => String(e?.kind ?? '') === 'clock' && e?.visible !== false));
  let blinkActive = $derived(elements.some((e) => blinks(e) && e?.visible !== false));
  let scrollActive = $derived(elements.some((e) => scrolls(e) && e?.wrap !== true && e?.visible !== false));
  // Blink phase (~530ms, matches the LCD cursor): elements flagged blink are
  // dropped from the frame on the "off" half.
  let blinkPhase = $derived(Math.floor(frameTime / 530) % 2 === 0);
  let continuousMotion = $derived(animActive || widgetMotion || arriving);
  let discreteMotion = $derived(editActive || blinkActive || scrollActive);

  // On-screen edit caret: the preview injects pixel.__edit = { active, elementId,
  // caret, kind }. Compute a blinking I-beam at the insertion point, mirroring
  // the text layout (font scale + alignment) so it lands between characters.
  let editBlink = $derived(Math.floor(frameTime / 530) % 2 === 0);
  let caretRect = $derived.by(() => {
    const es = pixel?.__edit;
    if (!es || es.active !== true) return null;
    const el = elements.find((e) => String(e?.id ?? '') === String(es.elementId ?? ''));
    if (!el) return null;
    const elX = Math.round(numberOr(el.x, 0));
    const elY = Math.round(numberOr(el.y, 0));
    const boxW = Math.max(0, Math.round(numberOr(el.w, 0)));
    const { scale: s, advance, height: glyphHeight } = pixelTextMetrics(el, pixel?.customFont);
    const info = controlInfo(String(el.sourceId ?? ''));
    // The rendered string is prefix + editText + suffix; the caret index is into
    // editText, so it sits past the prefix. Alignment uses the full rendered
    // width, so center/right-aligned edit fields track correctly too.
    const content = resolveZoneContent({ ...el, show: String(el.kind ?? 'edit') }, info, 16);
    const len = content.length;
    const prefixLen = String(el.prefix ?? '').length;
    const suffixLen = String(el.suffix ?? '').length;
    const rawLen = Math.max(0, len - prefixLen - suffixLen);
    const textW = len > 0 ? len * advance - s : 0;
    let startX = elX;
    if (boxW > 0) {
      const align = String(el.align ?? 'left');
      if (align === 'center') startX = elX + Math.round((boxW - textW) / 2);
      else if (align === 'right') startX = elX + boxW - textW;
    }
    const caret = String(es.kind ?? 'text') === 'choice'
      ? 0 : Math.max(0, Math.min(rawLen, Math.round(numberOr(es.caret, 0))));
    return { x: startX + (prefixLen + caret) * advance, y: elY, w: s, h: glyphHeight, on: editBlink };
  });

  function prefersReducedMotion() {
    return typeof window !== 'undefined' && window.matchMedia
      && window.matchMedia('(prefers-reduced-motion: reduce)').matches;
  }

  $effect(() => {
    // Explicit screen media is authored content. Reduced UI motion must not
    // silently pause a GIF, sprite sheet or selected animation preset. A clock is information,
    // so reduced-motion mode still advances it while decorative UI motion stays still.
    const reduced = prefersReducedMotion();
    const runContinuous = continuousMotion && (!reduced || animActive || (!!testKind && widgetMotion));
    const runDiscrete = clockActive || (!reduced && discreteMotion);
    if (!runContinuous && !runDiscrete) {
      frameTime = 0;
      return;
    }
    if (runContinuous) {
      let raf = 0;
      let origin = -1;
      const loop = (t) => {
        if (origin < 0) origin = t;
        if (hostShown) frameTime = t - origin;
        raf = requestAnimationFrame(loop);
      };
      raf = requestAnimationFrame(loop);
      return () => cancelAnimationFrame(raf);
    }

    // Clock text, blinking, and marquee windows change at human-scale intervals. Updating the
    // complete dot canvas at display refresh rate for them wastes almost every rendered frame.
    const origin = Date.now();
    const timer = setInterval(() => { if (hostShown) frameTime = Date.now() - origin; }, 100);
    return () => clearInterval(timer);
  });

  // --- Screen effects played here (utils/pixelEffects.js) ---
  // The panel opening (the power effect's clock, given to the canvas), a page showing (its elements
  // arriving), anything new (the backlight waking) and a message coming up (its flash).
  // When the panel opened, for the power effect: the first frame painted after it, not the moment the
  // preview began, as opening a panel can keep the page busy for half a second (WebKitGTK, software
  // rendering, 2026-11-29) and an effect timed from before that was over before it was seen. Until
  // then the screen is held where the effect starts: dark, or its first frame.
  let powerAt = $state(-1);
  let powerAsked = false;
  let powerFrame = 0;
  let arriving = $state(false);
  let arrivalStart = 0;
  let arrivalTimer = 0;
  let idle = $state(false);
  let idleTimer = 0;
  let flashSeq = $state(0);
  let fxPrevLayout = null;
  let fxPrevOverlay = '';
  function arrivalFor(index, el) {
    if (!arriving || !fx) return null;
    void frameTime;
    return arrivalAt(fx, index, performance.now() - arrivalStart, {
      x: numberOr(el?.x, 0), y: numberOr(el?.y, 0), w: numberOr(el?.w, 0), h: numberOr(el?.h, 8),
    });
  }
  function startArrival(at) {
    const f = fx;
    if (!arrives(f)) return;
    arrivalStart = at;
    arriving = true;
    clearTimeout(arrivalTimer);
    const until = at + arrivalDuration(f, elements.length) + 40 - performance.now();
    arrivalTimer = setTimeout(() => { arriving = false; }, Math.max(0, until));
  }
  onDestroy(() => {
    clearTimeout(arrivalTimer);
    clearTimeout(idleTimer);
    if (powerFrame && typeof cancelAnimationFrame === 'function') cancelAnimationFrame(powerFrame);
  });
  $effect(() => {
    const f = fx;
    const layoutId = activeLayoutId;
    const overlay = String(pixel?.__page?.overlayId ?? '');
    untrack(() => {
      if (!f) { fxPrevLayout = layoutId; fxPrevOverlay = overlay; return; }
      const now = performance.now();
      if (!powerAsked) {
        // Opened: the power effect plays first, and the elements arrive once it has.
        powerAsked = true;
        const begin = () => {
          powerFrame = 0;
          const at = performance.now();
          powerAt = at;
          const splashGlyphs = f.power === 'splash' ? splashLayout(f.splash, pixW, pixH).glyphs.length : 5;
          startArrival(at + (f.power === 'warmup' ? 0 : powerDuration(f.power, { glyphCount: splashGlyphs })));
        };
        if (typeof requestAnimationFrame === 'function') powerFrame = requestAnimationFrame(() => { powerFrame = requestAnimationFrame(begin); });
        else begin();
      } else if (fxPrevLayout !== null && layoutId !== fxPrevLayout) {
        startArrival(now);
      }
      if (f.messageFlash && overlay && overlay === layoutId && overlay !== fxPrevOverlay) flashSeq += 1;
      fxPrevLayout = layoutId;
      fxPrevOverlay = overlay;
    });
  });
  // What it says, at rest (not where a marquee has got to, nor a blink's off half), and its page:
  // anything new there wakes the backlight.
  let wordsAtRest = $derived.by(() => {
    if (!fx || !(fx.idleDim > 0)) return '';
    const words = elements.map((el, index) => {
      const kind = String(el?.kind ?? '');
      if (el?.visible === false || PIXEL_WIDGET_KINDS.has(kind) || kind === 'anim' || kind === 'bitmap' || kind === 'icon') return '';
      if (kind === 'clock') return formatClock(el?.clockFormat);
      return resolveZoneContent({ ...el, show: kind }, elementInfo(el, index), 16);
    });
    return `${activeLayoutId}\u0001${words.join('\u0001')}`;
  });
  // Keyed on the seconds alone, not on `fx`, which is made anew whenever the display's live data is:
  // on a busy panel that would restart the wait for ever and the screen would never dim.
  let idleSeconds = $derived(fx?.idleDim ?? 0);
  $effect(() => {
    void wordsAtRest;
    const seconds = idleSeconds;
    untrack(() => {
      clearTimeout(idleTimer);
      idle = false;
      if (seconds > 0) idleTimer = setTimeout(() => { idle = true; }, seconds * 1000);
    });
  });
  // The class names the animation, in this file's styles (Svelte scopes a keyframes' name, so an
  // inline `animation:` could not reach it); the delay is where it is now, should the layer be drawn
  // again partway, a delay into the past.
  let powerDim = $derived.by(() => {
    if (!fx || (fx.power !== 'fade' && fx.power !== 'warmup')) return null;
    // Held dark until its clock starts; then the animation, from where it is now.
    if (powerAt < 0) return { kind: '', style: `opacity:${fx.power === 'fade' ? 1 : 0.85};` };
    return { kind: fx.power, style: `animation-delay:-${Math.round(Math.max(0, performance.now() - powerAt))}ms;` };
  });
  let idleDimStyle = $derived(fx && fx.idleDim > 0
    ? `background:#000; opacity:${idle ? (1 - fx.idleLevel).toFixed(3) : 0}; transition:opacity 700ms ease;` : '');
  // The refresh band: the lit colour, faint, laid over the glass with a screen blend.
  let rollStyle = $derived.by(() => {
    if (!fx?.refreshRoll) return '';
    const band = cssColourAlpha(pixel?.litColour ?? 'FFF2F2F2', 0.16);
    return `background:linear-gradient(to bottom, transparent, ${band} 55%, transparent);`;
  });
  /** An ARGB or RGB hex as css rgba with alpha `a` (its own alpha times it). */
  function cssColourAlpha(value, a) {
    const raw = String(value ?? '').trim();
    const hex = /^[0-9a-f]{8}$/i.test(raw) ? raw.slice(2) : /^[0-9a-f]{6}$/i.test(raw) ? raw : 'F2F2F2';
    const own = /^[0-9a-f]{8}$/i.test(raw) ? parseInt(raw.slice(0, 2), 16) / 255 : 1;
    return `rgba(${parseInt(hex.slice(0, 2), 16)}, ${parseInt(hex.slice(2, 4), 16)}, ${parseInt(hex.slice(4, 6), 16)}, ${(own * a).toFixed(3)})`;
  }

  // Surface layers (bezel inset, backlight wash, scanlines, glass) — same look
  // and feel as the LCD so the two displays sit together visually.
  let surfaceStyle = $derived(`inset:${padding}px; background:${screenCss}; border-radius:5px;`);
  let backlightStyle = $derived(
    `background: radial-gradient(120% 140% at 50% 42%, ${backlightCss}, transparent 78%); opacity:${(0.35 + contrast * 0.5).toFixed(3)};`
  );
  let scanlineStyle = $derived(
    `background: repeating-linear-gradient(0deg, rgba(0,0,0,0.28) 0px, rgba(0,0,0,0.28) 1px, transparent 1px, transparent 3px);`
  );
  // Design-time grid overlay (editor aid). Cell = snap step (or 8) grid pixels,
  // scaled into screen pixels. Never shown outside the editor / at runtime.
  let gridStep = $derived(Math.max(2, Math.round(numberOr(pixel?.snapGrid, 0)) || 8));
  let gridStyle = $derived.by(() => {
    const cx = ((screenW / pixW) * gridStep).toFixed(2);
    const cy = ((screenH / pixH) * gridStep).toFixed(2);
    return `background-image:`
      + `repeating-linear-gradient(0deg, rgba(255,255,255,0.16) 0 1px, transparent 1px ${cy}px),`
      + `repeating-linear-gradient(90deg, rgba(255,255,255,0.16) 0 1px, transparent 1px ${cx}px);`;
  });
</script>

{#if pixel}
  <div class="pixel-surface" style={surfaceStyle} data-px-arriving={arriving ? '1' : '0'}>
    {#if backlightOn}
      <div class="pixel-layer" style={backlightStyle}></div>
    {/if}

    <div class="screen-fx" bind:this={screenWrap}>
    <LcdGraphicCanvas
      lines={[]}
      cols={1}
      rows={1}
      {litCss}
      {unlitCss}
      {brightness}
      {contrast}
      gamma={numberOr(pixel?.gamma, 1)}
      glow={numberOr(pixel?.glow, 0)}
      {showGhost}
      blinkOn={true}
      dotShape={dotShape}
      imageSrc={pixel?.imageSrc ?? ''}
      dither={pixel?.imageDither !== false}
      imageColour={pixel?.imageColour === true}
      animColour={pixel?.animColour === true}
      pixelWidth={pixW}
      pixelHeight={pixH}
      widgets={pixelWidgets}
      {texts}
      {bitmaps}
      customFontSrc={pixel?.customFont?.src ?? ''}
      cfGlyphW={numberOr(pixel?.customFont?.glyphW, 6)}
      cfGlyphH={numberOr(pixel?.customFont?.glyphH, 8)}
      cfCols={numberOr(pixel?.customFont?.cols, 16)}
      cfFirst={numberOr(pixel?.customFont?.first, 32)}
      caret={caretRect}
      anims={animElements}
      animMode={animMode}
      animSrc={pixel?.animSrc ?? ''}
      animFrames={numberOr(pixel?.animFrames, 0)}
      animSpriteCols={numberOr(pixel?.animSpriteCols, 0)}
      animFps={numberOr(pixel?.animFps, 12)}
      animLoop={pixel?.animLoop !== false}
      animPreset={pixel?.animPreset ?? 'wave'}
      animSpeed={numberOr(pixel?.animSpeed, 1)}
      animTick={frameTime}
      width={screenW}
      height={screenH}
      live={fxLive}
      power={fx?.power ?? 'off'}
      {powerAt}
      splashText={fx?.splash ?? ''}
      change={fx?.change ?? 'off'}
      pageKey={activeLayoutId}
      pageEffect={fx && DOT_PAGE_EFFECTS.includes(fx.page) ? fx.page : 'off'}
      afterglowMs={fx?.afterglowMs ?? 0}
      burnIn={fx?.burnIn === true}
    />
    </div>

    {#if showScanlines}
      <div class="pixel-layer" style={scanlineStyle}></div>
    {/if}
    {#if showGlass}
      <div class="pixel-layer pixel-glass" style={`background:linear-gradient(155deg, ${glassTintCss}, transparent 55%);`}></div>
    {/if}
    {#if rollStyle}
      <div class="pixel-layer px-roll-track"><div class="px-roll" data-px-roll style={rollStyle}></div></div>
    {/if}
    <!-- The backlight going down darkens what it lights, so the dims lie over the screen. -->
    {#if powerDim}
      <div class="pixel-layer px-dark" class:px-power-fade={powerDim.kind === 'fade'} class:px-power-warmup={powerDim.kind === 'warmup'} data-px-power-dim style={powerDim.style}></div>
    {/if}
    {#if idleDimStyle}
      <div class="pixel-layer" data-px-idle-dim={idle ? '1' : '0'} style={idleDimStyle}></div>
    {/if}
    {#if fx?.messageFlash && flashSeq > 0}
      {#key flashSeq}
        <div class="pixel-layer px-flash" data-px-flash={flashSeq} style={`background:${backlightCss}; animation-duration:${FLASH_MS}ms;`}></div>
      {/key}
    {/if}

    {#if editable && pixel?.showGrid}
      <div class="pixel-layer pixel-grid" style={gridStyle}></div>
    {/if}

    {#if editable}
      <!-- svelte-ignore a11y_no_static_element_interactions -->
      {#each overlayBoxes as box (box.i)}
        <div
          class="el-handle"
          class:selected={selectedElementId === box.id}
          data-element-id={box.id}
          class:dragging={dragEl?.i === box.i}
          style={`left:${box.left}px; top:${box.top}px; width:${box.width}px; height:${box.height}px;`}
          onmousedown={(event) => startElementDrag(box, event)}
          title={`Element ${box.i + 1}: ${box.w} × ${box.h} dots. Drag to move.`}
        >
          {#if selectedElementId === box.id}
            <span class="el-caption" class:below={box.top < 18}>#{box.i + 1} · {box.auto ? 'auto ' : ''}{box.w} × {box.h} dots</span>
          {/if}
          <div
            class="el-resize"
            class:resizing={resizeEl?.i === box.i}
            onmousedown={(event) => startElementResize(box, event)}
            title="Drag to resize (W×H)"
          ></div>
        </div>
      {/each}
    {/if}
  </div>
{/if}

<style>
  .pixel-surface {
    position: absolute;
    inset: 0;
    overflow: hidden;
    box-sizing: border-box;
    pointer-events: none;
  }

  .pixel-layer {
    position: absolute;
    inset: 0;
    pointer-events: none;
  }

  .screen-fx {
    position: absolute;
    inset: 0;
    pointer-events: none;
  }

  .pixel-glass {
    mix-blend-mode: screen;
  }

  .px-roll-track { overflow: hidden; }
  .px-roll {
    position: absolute;
    left: 0;
    right: 0;
    top: 0;
    height: 24%;
    mix-blend-mode: screen;
    animation: px-roll 3.2s linear infinite;
  }
  @keyframes px-roll { from { transform: translateY(-100%); } to { transform: translateY(420%); } }
  .px-dark { background: #000; }
  .px-power-fade { animation: px-power-fade 450ms ease-out both; }
  .px-power-warmup { animation: px-power-warmup 1200ms ease-out both; }
  .px-flash { mix-blend-mode: screen; opacity: 0; animation: px-flash 520ms linear both; }
  @keyframes px-power-fade { from { opacity: 1; } to { opacity: 0; } }
  @keyframes px-power-warmup { from { opacity: 0.85; } to { opacity: 0; } }
  @keyframes px-flash { 0% { opacity: 0; } 25% { opacity: 0.85; } 50% { opacity: 0; } 75% { opacity: 0.85; } 100% { opacity: 0; } }

  .el-handle {
    position: absolute;
    box-sizing: border-box;
    pointer-events: auto;
    cursor: move;
    border: 1px dashed transparent;
    border-radius: 2px;
    z-index: 5;
  }

  .el-handle:hover,
  .el-handle.selected,
  .el-handle.dragging {
    border-color: rgba(91, 155, 213, 0.9);
    background: rgba(91, 155, 213, 0.12);
  }

  .el-resize {
    position: absolute;
    right: -3px;
    bottom: -3px;
    width: 10px;
    height: 10px;
    box-sizing: border-box;
    pointer-events: auto;
    cursor: nwse-resize;
    border: 1px solid rgba(91, 155, 213, 0.95);
    background: rgba(20, 24, 21, 0.85);
    border-radius: 2px;
    opacity: 0;
    z-index: 6;
  }

  .el-handle:hover .el-resize,
  .el-handle.selected .el-resize,
  .el-handle.dragging .el-resize,
  .el-resize.resizing {
    opacity: 1;
  }
  .el-handle.selected { border: 1px solid #72BEF1; }
  .el-caption { position: absolute; bottom: 100%; left: -1px; padding: 1px 4px; white-space: nowrap; background: #094771; color: #FFF; font: 10px/14px sans-serif; pointer-events: none; }
  .el-caption.below { bottom: auto; top: 100%; }
</style>
