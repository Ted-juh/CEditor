<script>
  // Listbox — an always-open, scrollable list of the control's Value rows with
  // rich rows (icon / subtitle / badge / swatch / section headers), selection
  // styles, zebra / cards, hover, now-playing and a match highlight. Visual
  // only; selection / scroll / hover are driven by the preview surface.
  import {
    listboxRows, listboxConfig, isSelectableRow,
    listboxRowHeight, listboxRowGap, listboxPadTop,
    listboxContentHeight, listboxMaxScroll, listboxFilterHeight,
  } from '../utils/listboxLayout.js';
  import { onDestroy, untrack } from 'svelte';
  import {
    listboxMotionOf, flashAt, cascadeDelay, demoAt, scrollToShow, demoPlays, FLASH_MS, CASCADE_MS,
  } from '../utils/listboxMotion.js';

  let {
    control = null, width = 0, height = 0,
    selectedValue = undefined,   // single-select value
    selectedValues = null,       // Set of values (multi-select)
    pendingValue = undefined,    // row awaiting confirm (double/enter modes)
    nowPlayingValue = undefined, // the live/recalled row (▶ marker)
    hoveredIndex = -1,           // row under the pointer
    scrollTop = 0,
    matchQuery = '',             // substring to highlight (search)
    filterText = '',             // filter-box query (reduces the visible rows)
    focused = false,             // control holds keyboard focus (draws a focus ring)
    interactive = false,
    tabIndex = undefined,
    ariaLabel = '',
    ariaDisabled = undefined,
    onfocus = null,
    onblur = null,
    live = false,                // Preview and the plug-in: the showcase's motion plays (utils/listboxMotion.js)
  } = $props();

  function css(hex, fallback = 'rgba(224,224,224,1)') {
    const s = String(hex ?? '').replace(/^#/, '').trim();
    if (/^[0-9a-fA-F]{8}$/.test(s)) {
      const a = parseInt(s.slice(0, 2), 16) / 255;
      return `rgba(${parseInt(s.slice(2, 4), 16)},${parseInt(s.slice(4, 6), 16)},${parseInt(s.slice(6, 8), 16)},${a})`;
    }
    if (/^[0-9a-fA-F]{6}$/.test(s)) {
      return `rgba(${parseInt(s.slice(0, 2), 16)},${parseInt(s.slice(2, 4), 16)},${parseInt(s.slice(4, 6), 16)},1)`;
    }
    return fallback;
  }

  let cfg = $derived(listboxConfig(control));
  let effFilter = $derived(String(filterText ?? ''));
  let rows = $derived(listboxRows(control, effFilter));
  let rowH = $derived(listboxRowHeight(control));
  let gap = $derived(listboxRowGap(control));
  let padTop = $derived(listboxPadTop(control)); // includes the filter-bar height
  let padBottom = $derived(Math.max(0, Number(control?._children?.ContentLayout?.paddingTop) || 6));
  let effMatch = $derived(String(matchQuery || effFilter || ''));
  let font = $derived(control?._children?.Text?._children?.Font ?? null);
  let textCss = $derived(css(control?._children?.Text?._children?.Fill?.colour, 'rgba(224,224,224,1)'));
  let accentCss = $derived(css(cfg.accentColour || control?._children?.Background?._children?.Border?.colour, 'rgba(137,194,255,0.9)'));
  let fontFamily = $derived(String(font?.family ?? 'Arial'));
  let fontSize = $derived(Math.max(6, Number(font?.size) || 12));
  let fontWeight = $derived(Number(font?.weightValue) || 400);
  let alignH = $derived(String(control?._children?.ContentLayout?.horizontalAlign ?? 'left'));
  let padLeft = $derived(Math.max(0, Number(control?._children?.ContentLayout?.paddingLeft) || 10));

  let selStyle = $derived(String(cfg.selectionStyle ?? 'bar'));
  let stride = $derived(rowH + gap);

  // --- Motion (utils/listboxMotion.js; the Components showcase's Listbox) ----------------------------------
  // In Preview and the plug-in only; the Demo in Preview only (`__testSignals`), never in a plug-in, and
  // drawn: it moves the highlight, the pick and the scroll as drawn, and sends nothing. A pointer over the
  // list takes it over; two seconds after it leaves, or after a pick, it carries on. Under reduced motion
  // nothing moves: no Demo, no flash, no pulse, the rows there at once.
  function prefersReducedMotion() {
    return typeof window !== 'undefined' && window.matchMedia && window.matchMedia('(prefers-reduced-motion: reduce)').matches;
  }
  const nowMs = () => (typeof performance !== 'undefined' ? performance.now() : Date.now());
  let motion = $derived(listboxMotionOf(cfg));
  let fxLive = $derived(live && !prefersReducedMotion());
  let demoOn = $derived(fxLive && motion.demo !== 'off' && cfg.__testSignals !== false && cfg.multiSelect !== true);
  let now = $state(nowMs());
  let releasedAt = $state(-1);
  let demoSince = $state(nowMs());
  let flashedAt = $state(-1);
  let held = $derived(hoveredIndex >= 0);
  let wasHeld = false;
  $effect(() => {
    const h = held;
    untrack(() => { if (wasHeld && !h) releasedAt = nowMs(); wasHeld = h; });
  });
  let lastPicked = null;
  $effect(() => {
    const v = String(selectedValue ?? '');
    untrack(() => { if (lastPicked !== null && v !== lastPicked) releasedAt = nowMs(); lastPicked = v; });
  });
  let places = $derived(rows.map((r, i) => (isSelectableRow(r) ? i : -1)).filter((i) => i >= 0));
  let playing = $derived(demoOn && places.length > 0 && demoPlays(now, releasedAt, held));
  let demoStart = $state(0);
  let wasPlaying = false;
  $effect(() => {
    const on = playing;
    untrack(() => {
      if (on && !wasPlaying) {
        const at = places.findIndex((i) => String(rowValue(rows[i])) === String(selectedValue ?? ''));
        demoStart = Math.max(0, at);
        demoSince = nowMs();
      }
      wasPlaying = on;
    });
  });
  let demo = $derived(playing ? demoAt(now - demoSince, places, demoStart, motion.demo) : null);
  // What is drawn: the Demo's highlight, pick and scroll, or the real ones.
  let drawnHover = $derived(demo ? demo.hover : hoveredIndex);
  let drawnSelected = $derived(demo && demo.pick >= 0 ? rowValue(rows[demo.pick]) : selectedValue);
  let drawnScroll = $derived(demo ? scrollToShow(demo.hover, stride, 0, rowH, Math.max(0, height - padTop - padBottom), maxScroll) : scrollTop);
  let pickedIndex = $derived(rows.findIndex((r) => r.isHeader !== true && isSelected(r)));
  let lastIndex = null;
  $effect(() => {
    const at = pickedIndex;
    untrack(() => { if (lastIndex !== null && at !== lastIndex && fxLive) flashedAt = nowMs(); lastIndex = at; });
  });
  let flash = $derived(motion.pickFlash && fxLive ? flashAt(now - flashedAt) : 0);
  // The rows arrive once, as the list is first drawn live.
  let cascading = $state(false);
  let cascadeDone = false;
  $effect(() => {
    if (!(motion.cascade && fxLive) || cascadeDone) return;
    untrack(() => {
      cascadeDone = true;
      cascading = true;
      setTimeout(() => { cascading = false; }, cascadeDelay(rows.length) + CASCADE_MS + 60);
    });
  });
  let moving = $derived(demoOn || (flashedAt >= 0 && now - flashedAt < FLASH_MS + 40));
  let raf = 0;
  function tick() {
    raf = 0;
    now = nowMs();
    if (moving) raf = requestAnimationFrame(tick);
  }
  $effect(() => {
    void flashedAt; void releasedAt;
    if (moving || flashedAt >= 0) untrack(() => { if (!raf && typeof requestAnimationFrame !== 'undefined') raf = requestAnimationFrame(tick); });
  });
  onDestroy(() => { if (raf) cancelAnimationFrame(raf); });

  // Sliding selection indicator (animated): the visible-row index of the
  // single-selected row, so a bar can transition between rows.
  let selIndex = $derived.by(() => {
    if (cfg.selectionAnim !== true || cfg.multiSelect === true) return -1;
    return rows.findIndex((r) => r.isHeader !== true && isSelected(r));
  });

  // Accessibility: a stable id base for options + the active-descendant index
  // (the keyboard browse cursor — the pending row if one is armed, else the
  // selected row). Screen readers follow aria-activedescendant to this option.
  let idBase = $derived(`lb-${String(control?._children?.Core?.id ?? 'x')}`);
  function optionId(i) { return `${idBase}-opt-${i}`; }
  let activeIndex = $derived.by(() => {
    const pv = String(pendingValue ?? '');
    if (pv) {
      const at = rows.findIndex((r) => r.isHeader !== true && String(rowValue(r)) === pv);
      if (at >= 0) return at;
    }
    return rows.findIndex((r) => r.isHeader !== true && isSelected(r));
  });

  // Scrollbar thumb geometry (visual indicator of position).
  let scrollbarMode = $derived(String(cfg.scrollbar ?? 'auto'));
  let contentH = $derived(listboxContentHeight(control, effFilter));
  let maxScroll = $derived(listboxMaxScroll(control, height, effFilter));
  let showScrollbar = $derived(scrollbarMode !== 'hidden' && maxScroll > 0 && (scrollbarMode === 'always' || scrollbarMode === 'thin' || scrollbarMode === 'auto'));
  let thumb = $derived.by(() => {
    if (!showScrollbar || contentH <= 0) return null;
    const trackH = Math.max(1, height);
    const h = Math.max(18, Math.round((trackH / contentH) * trackH));
    const t = Math.round((Math.max(0, drawnScroll) / Math.max(1, maxScroll)) * (trackH - h));
    return { top: Math.max(0, Math.min(trackH - h, t)), height: h };
  });

  function rowValue(row) { return row?.internalValue ?? row?.id ?? ''; }
  function isSelected(row) {
    if (selectedValues && typeof selectedValues.has === 'function') return selectedValues.has(String(rowValue(row)));
    return String(rowValue(row)) === String(drawnSelected ?? '');
  }
  function isNowPlaying(row) {
    return nowPlayingValue !== undefined && String(rowValue(row)) === String(nowPlayingValue);
  }
  function isPending(row) {
    return pendingValue !== undefined && pendingValue !== '' && String(rowValue(row)) === String(pendingValue);
  }
  function isImageIcon(icon) {
    const s = String(icon ?? '');
    return s.startsWith('data:') || /^https?:\/\//.test(s) || /\.(png|jpe?g|gif|svg|webp)$/i.test(s);
  }
  // Split a label into [before, match, after] for the highlight span.
  function matchParts(label) {
    const q = String(effMatch ?? '').trim();
    const s = String(label ?? '');
    if (!q || cfg.highlightMatch === false) return [s, '', ''];
    const i = s.toLowerCase().indexOf(q.toLowerCase());
    if (i < 0) return [s, '', ''];
    return [s.slice(0, i), s.slice(i, i + q.length), s.slice(i + q.length)];
  }
</script>

<div
  class="listbox"
  data-lb-playing={playing ? '1' : '0'}
  data-lb-hover={drawnHover}
  data-lb-pick={pickedIndex}
  class:zebra={cfg.zebra === true}
  class:fade-edges={cfg.fadeEdges === true}
  class:focused={focused === true}
  role="listbox"
  aria-multiselectable={cfg.multiSelect === true}
  aria-activedescendant={activeIndex >= 0 ? optionId(activeIndex) : undefined}
  aria-label={ariaLabel || undefined}
  aria-disabled={ariaDisabled}
  tabindex={interactive ? tabIndex : undefined}
  onfocus={interactive ? onfocus : undefined}
  onblur={interactive ? onblur : undefined}
  style={`width:${width}px; height:${height}px; color:${textCss}; font-family:${fontFamily}; font-size:${fontSize}px; font-weight:${fontWeight}; padding-top:${padTop}px; padding-bottom:${padBottom}px; --lb-accent:${accentCss};`}
>
  {#if thumb}
    <div class="listbox-scrollbar" class:thin={scrollbarMode === 'thin'}>
      <div class="listbox-thumb" style={`top:${thumb.top}px; height:${thumb.height}px;`}></div>
    </div>
  {/if}
  {#if rows.length === 0}
    <div class="listbox-empty" style={`padding-left:${padLeft}px;`}>{cfg.emptyText ?? 'No items'}</div>
  {:else}
    <div class="listbox-viewport" style={`padding-top:${padTop}px; clip-path:inset(${listboxFilterHeight(control)}px 0 0 0);`}>
    <div class="listbox-scroll" class:lb-demo-scroll={playing && cfg.scrollMode === 'smooth'} style={`transform: translateY(${-Math.max(0, drawnScroll)}px);`}>
      {#if selIndex >= 0}
        <div class="listbox-sel-indicator" class:ind-outline={selStyle === 'outline'} style={`transform: translateY(${selIndex * stride}px); height:${rowH}px;`}></div>
      {/if}
      {#each rows as row, i}
        {#if row.isHeader === true}
          <div class="listbox-header" style={`height:${rowH}px; margin-bottom:${gap}px; padding-left:${padLeft}px;`}>{row.displayText ?? ''}</div>
        {:else}
          {@const sel = isSelected(row)}
          {@const disabled = row.enabled === false}
          {@const parts = matchParts(row.displayText)}
          <div
            id={optionId(i)}
            class="listbox-row"
            class:selected={sel}
            class:disabled
            class:active-descendant={i === activeIndex && focused}
            class:pending={isPending(row) && !sel}
            class:hovered={i === drawnHover && cfg.hoverHighlight !== false}
            class:lb-cascade={cascading}
            class:card={cfg.cardRows === true}
            class:sel-bar={sel && selStyle === 'bar' && cfg.selectionAnim !== true}
            class:sel-stripe={sel && selStyle === 'stripe' && cfg.selectionAnim !== true}
            class:sel-outline={sel && selStyle === 'outline' && cfg.selectionAnim !== true}
            class:sel-bold={sel && selStyle === 'bold'}
            class:now-playing={cfg.nowPlaying === true && isNowPlaying(row)}
            class:hov-glow={cfg.hoverAnim === 'glow'}
            class:hov-slide={cfg.hoverAnim === 'slide'}
            class:hov-scale={cfg.hoverAnim === 'scale'}
            class:hov-icon={cfg.hoverAnim === 'icon'}
            role="option"
            aria-selected={sel}
            aria-disabled={disabled}
            style={`height:${rowH}px; margin-bottom:${gap}px; padding-left:${padLeft}px; text-align:${alignH};${cascading ? ` animation-delay:${cascadeDelay(i)}ms;` : ''}`}
          >
            {#if sel && motion.pickPulse && fxLive}<span class="lb-pulse" aria-hidden="true"></span>{/if}
            {#if sel && motion.pickFlash && flash > 0}<span class="lb-flash" aria-hidden="true" style={`opacity:${(flash * 0.6).toFixed(3)};`}></span>{/if}
            {#if cfg.showSwatch === true && row.swatch}
              <span class="lb-swatch" style={`background:${css(row.swatch, 'transparent')};`}></span>
            {/if}
            {#if cfg.showIcons !== false && row.icon}
              {#if isImageIcon(row.icon)}
                <img class="lb-icon" src={row.icon} alt="" style={`width:${Math.round(fontSize * 1.2)}px;height:${Math.round(fontSize * 1.2)}px;`} />
              {:else}
                <span class="lb-icon-glyph">{row.icon}</span>
              {/if}
            {/if}
            <span class="lb-body">
              <span class="lb-label">{parts[0]}{#if parts[1]}<mark class="lb-match">{parts[1]}</mark>{/if}{parts[2]}</span>
              {#if cfg.twoLine === true && row.subtitle}
                <span class="lb-subtitle" style={`font-size:${Math.round(fontSize * 0.82)}px;`}>{row.subtitle}</span>
              {/if}
            </span>
            {#if cfg.showBadges !== false && row.badge}
              <span class="lb-badge">{row.badge}</span>
            {/if}
            {#if sel && selStyle === 'check'}
              <span class="lb-check">✓</span>
            {/if}
            {#if cfg.multiSelect === true}
              <span class="lb-checkbox" class:on={sel}>{sel ? '☑' : '☐'}</span>
            {/if}
          </div>
        {/if}
      {/each}
    </div>
    </div>
  {/if}
</div>

<style>
  .listbox {
    position: absolute;
    inset: 0;
    box-sizing: border-box;
    overflow: hidden;
    pointer-events: none;
  }
  .listbox-viewport {
    position: absolute;
    inset: 0;
    box-sizing: border-box;
  }
  .listbox-scroll {
    display: flex;
    flex-direction: column;
    will-change: transform;
  }
  .listbox-empty {
    display: flex;
    align-items: center;
    height: 100%;
    opacity: 0.5;
    font-style: italic;
  }
  .listbox-header {
    display: flex;
    align-items: flex-end;
    box-sizing: border-box;
    font-weight: 700;
    text-transform: uppercase;
    letter-spacing: 0.05em;
    opacity: 0.6;
    font-size: 0.82em;
    padding-bottom: 2px;
    overflow: hidden;
    white-space: nowrap;
  }
  .listbox-row {
    position: relative;
    display: flex;
    align-items: center;
    gap: 6px;
    box-sizing: border-box;
    padding-right: 6px;
    white-space: nowrap;
    overflow: hidden;
    transition: background 120ms ease, transform 120ms ease, box-shadow 120ms ease;
  }
  .zebra .listbox-row:nth-child(even) { background: rgba(255, 255, 255, 0.035); }
  .listbox-row.card {
    margin-left: 4px;
    margin-right: 4px;
    border-radius: 5px;
    background: rgba(255, 255, 255, 0.04);
  }
  .listbox-row.disabled { opacity: 0.4; }
  .listbox-row.hovered { background: rgba(255, 255, 255, 0.08); }

  /* Keyboard focus (G1): a ring on the whole list + on the active option. */
  .listbox.focused { box-shadow: inset 0 0 0 2px color-mix(in srgb, var(--lb-accent) 70%, transparent); border-radius: 4px; }
  .listbox-row.active-descendant::after {
    content: ""; position: absolute; inset: 1px; border-radius: 3px;
    box-shadow: inset 0 0 0 1.5px var(--lb-accent); pointer-events: none; z-index: 2;
  }

  /* Selection styles */
  .listbox-row.sel-bar, .zebra .listbox-row.sel-bar { background: var(--lb-accent); color: #0B0B0B; }
  .listbox-row.sel-bold { font-weight: 700; }
  .listbox-row.sel-stripe::before {
    content: ""; position: absolute; left: 0; top: 0; bottom: 0; width: 4px; background: var(--lb-accent);
  }
  .listbox-row.sel-stripe { background: rgba(255, 255, 255, 0.05); }
  .listbox-row.sel-outline { box-shadow: inset 0 0 0 1.5px var(--lb-accent); }

  /* Pending pick (awaiting confirm in double/enter modes) */
  .listbox-row.pending { box-shadow: inset 0 0 0 1px var(--lb-accent); }
  .listbox-row.pending::before {
    content: ""; position: absolute; inset: 0; background: var(--lb-accent); opacity: 0.12;
  }

  /* Animated selection indicator (slides between rows) */
  .listbox-sel-indicator {
    position: absolute; left: 0; right: 0; top: 0; z-index: 0;
    background: var(--lb-accent); opacity: 0.22;
    border-left: 3px solid var(--lb-accent);
    box-sizing: border-box;
    transition: transform 160ms cubic-bezier(0.22, 0.61, 0.36, 1), height 160ms ease;
    will-change: transform;
  }
  .listbox-sel-indicator.ind-outline {
    background: transparent; box-shadow: inset 0 0 0 1.5px var(--lb-accent); border-left: none;
  }
  .listbox-row { z-index: 1; background: transparent; }

  .listbox-row.now-playing::after {
    content: "▶"; position: absolute; right: 6px; font-size: 0.7em; color: var(--lb-accent);
  }

  /* Hover animations */
  /* The showcase's motion (utils/listboxMotion.js). */
  .listbox-scroll.lb-demo-scroll { transition: transform 320ms cubic-bezier(0.2, 0.8, 0.3, 1); }
  .listbox-row.lb-cascade { animation: lb-in 260ms ease-out backwards; }
  @keyframes lb-in { from { opacity: 0; transform: translateY(-8px); } to { opacity: 1; transform: none; } }
  .lb-flash, .lb-pulse { position: absolute; inset: 0; border-radius: inherit; pointer-events: none; background: var(--lb-accent); }
  .lb-pulse { animation: lb-pulse 1.8s ease-in-out infinite; opacity: 0; }
  @keyframes lb-pulse { 0%, 100% { opacity: 0; } 50% { opacity: 0.28; } }
  .listbox-row.hovered.hov-glow { box-shadow: inset 0 0 0 1px var(--lb-accent), 0 0 8px -2px var(--lb-accent); }
  .listbox-row.hovered.hov-slide { transform: translateX(3px); }
  .listbox-row.hovered.hov-scale { transform: scale(1.02); z-index: 1; }
  .listbox-row.hov-icon .lb-icon,
  .listbox-row.hov-icon .lb-icon-glyph { opacity: 0; transition: opacity 120ms ease; }
  .listbox-row.hovered.hov-icon .lb-icon,
  .listbox-row.hovered.hov-icon .lb-icon-glyph { opacity: 1; }

  .lb-swatch { flex: 0 0 auto; width: 3px; align-self: stretch; margin: 3px 2px 3px 0; border-radius: 2px; }
  .lb-icon { flex: 0 0 auto; object-fit: contain; }
  .lb-icon-glyph { flex: 0 0 auto; }
  .lb-body { display: flex; flex-direction: column; justify-content: center; min-width: 0; flex: 1 1 auto; overflow: hidden; }
  .lb-label { overflow: hidden; text-overflow: ellipsis; }
  .lb-subtitle { opacity: 0.6; overflow: hidden; text-overflow: ellipsis; }
  .lb-match { background: rgba(255, 220, 90, 0.35); color: inherit; border-radius: 2px; }
  .lb-badge {
    flex: 0 0 auto; font-size: 0.72em; padding: 1px 5px; border-radius: 8px;
    background: rgba(255, 255, 255, 0.14); opacity: 0.85;
  }
  .lb-check { flex: 0 0 auto; color: var(--lb-accent); font-weight: 700; }
  .lb-checkbox { flex: 0 0 auto; opacity: 0.8; }

  .listbox-scrollbar {
    position: absolute; top: 2px; right: 2px; bottom: 2px; width: 6px; z-index: 3;
    border-radius: 3px; pointer-events: none;
  }
  .listbox-scrollbar.thin { width: 3px; }
  .listbox-thumb {
    position: absolute; right: 0; width: 100%;
    background: rgba(255, 255, 255, 0.28); border-radius: 3px;
  }

  .fade-edges::before, .fade-edges::after {
    content: ""; position: absolute; left: 0; right: 0; height: 14px; pointer-events: none; z-index: 2;
  }
  .fade-edges::before { top: 0; background: linear-gradient(to bottom, rgba(0,0,0,0.35), transparent); }
  .fade-edges::after { bottom: 0; background: linear-gradient(to top, rgba(0,0,0,0.35), transparent); }
</style>
