<script>
  /**
   * Menu Bar — the strip of titles (utils/menuBarModel.js).
   *
   * Only the strip: each title's menu is the panel's one menu (ScriptMenu.svelte), opened by the
   * surface under the title it belongs to, which is why every title carries `data-menubar-item`.
   * The browser lays the titles out, since their widths are their text's; the surface asks the
   * page where a title is rather than working it out twice.
   *
   * A bar with more titles than fit shows as many as do and then "»" (MENU_BAR_MORE), whose menu
   * the surface fills with the rest; it reads which those are from `data-menubar-hidden` here. To
   * know what fits, every title is also laid out once in a row nobody sees and measured there. A
   * bar too narrow even for its first title cuts it short, and its text travels while it is lit.
   *
   * `open` is the title whose menu is showing and `lit` the one the keyboard is on; `states` is
   * what scripts have changed about rows while the panel runs (ce.ui.menuRow).
   */
  import { MENU_BAR_MORE, barTitles, fitTitles, readMenuBar } from '../utils/menuBarModel.js';
  import { withRowState } from '../utils/menuModel.js';
  import { storedFonts, storedIcons, ensureStoredFontLoaded } from '../stores/appSettings.js';
  import { documentIcons, resolveIcon } from '../utils/documentIcons.js';

  let { control = null, width = 0, height = 0, open = '', lit = '', states = null } = $props();

  function css(hex, fallback) {
    const s = String(hex ?? '').replace(/^#/, '').trim();
    if (/^[0-9a-fA-F]{8}$/.test(s)) {
      return `rgba(${parseInt(s.slice(2, 4), 16)},${parseInt(s.slice(4, 6), 16)},${parseInt(s.slice(6, 8), 16)},${parseInt(s.slice(0, 2), 16) / 255})`;
    }
    if (/^[0-9a-fA-F]{6}$/.test(s)) return `#${s}`;
    return fallback;
  }

  let bar = $derived(readMenuBar(control?._children?.MenuBar));
  let titles = $derived(barTitles(withRowState(bar.rows, states)));
  const JUSTIFY = { left: 'flex-start', center: 'center', right: 'flex-end' };
  const INSET = 2;   // the bar's own padding, each side

  // The font as the page knows it: one from the font library is fetched, and has a name of its own.
  let storedFont = $derived(bar.fontFamily
    ? ($storedFonts.find((font) => font.enabled && font.cssFamily === bar.fontFamily) ?? $storedFonts.find((font) => font.enabled && font.family === bar.fontFamily) ?? null)
    : null);
  $effect(() => { if (storedFont) ensureStoredFontLoaded(storedFont, { delayMs: 0 }); });
  let family = $derived((storedFont?.cssFamily ?? bar.fontFamily).replace(/['\\]/g, ''));

  // What fits. `sizes` is each entry's width in the unseen row, then that of "»"; it is read again
  // whenever that row changes size, which is also when a font arrives.
  let sizer = $state(null);
  let sizes = $state(null);
  function measure() {
    if (!sizer) return;
    // A rule's margins are part of what it takes, and no part of its width.
    const next = Array.from(sizer.children, (el) => el.offsetWidth + (el.classList.contains('rule') ? 8 : 0));
    if (!sizes || next.length !== sizes.length || next.some((w, i) => w !== sizes[i])) sizes = next;
  }
  $effect(() => {
    void titles; void bar.itemPadding; void bar.fontSize; void bar.bold; void bar.fontWeight; void family;
    if (!sizer) return undefined;
    measure();
    if (typeof ResizeObserver !== 'function') return undefined;
    const watch = new ResizeObserver(measure);
    watch.observe(sizer);
    return () => watch.disconnect();
  });
  let room = $derived(Math.max(0, width - INSET * 2));
  let shown = $derived(sizes && sizes.length === titles.length + 1
    ? fitTitles(sizes.slice(0, -1), room, sizes.at(-1), bar.gap, (i) => titles[i]?.separator === true)
    : titles.length);
  let hidden = $derived(titles.slice(shown).filter((title) => !title.separator));
  // The one title a too-narrow bar shows is cut to what room there is, and says by how much.
  let cut = $derived.by(() => {
    if (!sizes || shown !== 1 || !titles.length) return null;
    const mine = Math.max(0, room - (hidden.length ? sizes.at(-1) + bar.gap : 0));
    return sizes[0] > mine ? { width: mine, by: sizes[0] - mine } : null;
  });

  function iconOf(title) {
    const icon = title.icon ? resolveIcon({ assetId: title.icon, name: title.icon }, $storedIcons, $documentIcons) : null;
    if (!icon?.dataUrl) return null;
    return { url: icon.dataUrl, vector: icon.isVector === true || /^data:image\/svg/.test(icon.dataUrl) };
  }
</script>

<div
  class="menubar"
  style:width={`${width}px`}
  style:height={`${height}px`}
  style:gap={`${bar.gap}px`}
  style:justify-content={JUSTIFY[bar.align]}
  style:font-size={`${bar.fontSize}px`}
  style:font-weight={bar.fontWeight || (bar.bold ? 600 : 400)}
  style:font-family={family ? `'${family}', 'IBM Plex Sans', system-ui, sans-serif` : null}
  style:--bar-title-radius={bar.titleStyle === 'pill' ? '999px' : `${bar.titleRadius}px`}
  data-title-style={bar.titleStyle}
  style:color={css(bar.textColour, '#DDD')}
  style:--bar-lit={css(bar.litColour, '#3A5A80')}
  style:--bar-lit-text={css(bar.litTextColour, '#FFF')}
>
  {#each titles.slice(0, shown) as title, index (title.id)}
    {#if title.separator}
      <span class="rule" aria-hidden="true"></span>
    {:else}
      {@const icon = iconOf(title)}
      <div
        class="title"
        class:lit={open === title.id || lit === title.id}
        class:off={!title.enabled}
        class:cut={!!cut && index === 0}
        style:max-width={cut && index === 0 ? `${cut.width}px` : null}
        style:--bar-travel={cut && index === 0 ? `${-cut.by}px` : null}
        style:--bar-travel-time={cut && index === 0 ? `${Math.max(1.5, cut.by / 30)}s` : null}
        role="menuitem"
        aria-haspopup={title.hasMenu ? 'menu' : undefined}
        aria-expanded={title.hasMenu ? open === title.id : undefined}
        aria-disabled={!title.enabled}
        aria-keyshortcuts={title.shortcut || undefined}
        data-menubar-item={title.id}
        style:padding={`0 ${bar.itemPadding}px`}
      >
        {#if icon?.vector}<span class="icon" style={`-webkit-mask-image:url("${icon.url}");mask-image:url("${icon.url}");`}></span>
        {:else if icon}<img class="icon" src={icon.url} alt="" />{/if}
        <!-- The title's key, where it is Alt and a character of the label: that character underlined. -->
        <span class="label">{#if title.mnemonic >= 0}{title.label.slice(0, title.mnemonic)}<u>{title.label[title.mnemonic]}</u>{title.label.slice(title.mnemonic + 1)}{:else}{title.label}{/if}</span>
      </div>
    {/if}
  {/each}
  {#if hidden.length}
    <div
      class="title more"
      class:lit={open === MENU_BAR_MORE || lit === MENU_BAR_MORE}
      role="menuitem"
      aria-haspopup="menu"
      aria-expanded={open === MENU_BAR_MORE}
      aria-label={`More: ${hidden.map((title) => title.label).join(', ')}`}
      data-menubar-item={MENU_BAR_MORE}
      data-menubar-hidden={JSON.stringify(hidden.map((title) => title.id))}
      style:padding={`0 ${Math.min(bar.itemPadding, 6)}px`}
    ><span class="label" aria-hidden="true">»</span></div>
  {/if}
  <!-- Every title once more, where nobody sees or touches them: what each would take. -->
  <div class="sizer" bind:this={sizer} aria-hidden="true">
    {#each titles as title (title.id)}
      {#if title.separator}
        <span class="rule"></span>
      {:else}
        <div class="title" style:padding={`0 ${bar.itemPadding}px`}>
          {#if title.icon}<span class="icon"></span>{/if}
          <span class="label">{title.label}</span>
        </div>
      {/if}
    {/each}
    <div class="title more" style:padding={`0 ${Math.min(bar.itemPadding, 6)}px`}><span class="label">»</span></div>
  </div>
</div>

<style>
  .menubar {
    position: absolute;
    inset: 0;
    box-sizing: border-box;
    display: flex;
    align-items: stretch;
    padding: 2px;
    overflow: hidden;
    font-family: 'IBM Plex Sans', system-ui, sans-serif;
    line-height: 1;
    user-select: none;
    cursor: default;
  }
  .title {
    display: flex;
    align-items: center;
    gap: 5px;
    box-sizing: border-box;
    border: 1px solid transparent;
    border-radius: var(--bar-title-radius, 3px);
    white-space: nowrap;
    flex: 0 0 auto;
  }
  .title.lit { background: var(--bar-lit); color: var(--bar-lit-text); }
  /* The lit title's other forms: a frame in the lit colour, or a line under the title. Both keep
     the bar's own text colour, since nothing is filled behind it. */
  [data-title-style='outline'] .title.lit { background: none; color: inherit; border-color: var(--bar-lit); }
  [data-title-style='underline'] .title.lit { background: none; color: inherit; border-radius: 0; box-shadow: inset 0 -2px 0 var(--bar-lit); }
  .title.off { opacity: 0.45; }
  /* Cut short: the text is clipped, fades at the cut, and travels to its end and back while lit. */
  .title.cut { overflow: hidden; justify-content: flex-start; -webkit-mask-image: linear-gradient(90deg, #000 calc(100% - 10px), transparent); mask-image: linear-gradient(90deg, #000 calc(100% - 10px), transparent); }
  .title.cut .label { flex: 0 0 auto; }
  .title.cut.lit .label { animation: bar-travel var(--bar-travel-time, 3s) ease-in-out 0.4s infinite alternate; }
  @keyframes bar-travel { from { transform: translateX(0); } to { transform: translateX(calc(var(--bar-travel, 0px) - 12px)); } }
  @media (prefers-reduced-motion: reduce) { .title.cut.lit .label { animation: none; } }
  .sizer { position: absolute; left: 0; top: 0; display: flex; align-items: stretch; height: 100%; visibility: hidden; pointer-events: none; }
  .sizer .rule { margin: 4px 4px; }
  .label u { text-decoration-thickness: 1px; text-underline-offset: 2px; }
  .rule { flex: 0 0 1px; margin: 4px 4px; background: currentColor; opacity: 0.25; }
  .icon { display: block; width: 1.1em; height: 1.1em; object-fit: contain; flex: 0 0 auto; }
  span.icon { background: currentColor; -webkit-mask: center / contain no-repeat; mask: center / contain no-repeat; }
</style>
