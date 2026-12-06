<script>
  /**
   * Menu Bar — the strip of titles (utils/menuBarModel.js).
   *
   * Only the strip: each title's menu is the panel's one menu (ScriptMenu.svelte), opened by the
   * surface under the title it belongs to, which is why every title carries `data-menubar-item`.
   * The browser lays the titles out, since their widths are their text's; the surface asks the
   * page where a title is rather than working it out twice.
   *
   * `open` is the title whose menu is showing and `lit` the one the keyboard is on; `states` is
   * what scripts have changed about rows while the panel runs (ce.ui.menuRow).
   */
  import { barTitles, readMenuBar } from '../utils/menuBarModel.js';
  import { withRowState } from '../utils/menuModel.js';
  import { storedIcons } from '../stores/appSettings.js';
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
  style:font-weight={bar.bold ? 600 : 400}
  style:font-family={bar.fontFamily ? `'${bar.fontFamily.replace(/['\\]/g, '')}', 'IBM Plex Sans', system-ui, sans-serif` : null}
  style:--bar-title-radius={bar.titleStyle === 'pill' ? '999px' : `${bar.titleRadius}px`}
  data-title-style={bar.titleStyle}
  style:color={css(bar.textColour, '#DDD')}
  style:--bar-lit={css(bar.litColour, '#3A5A80')}
  style:--bar-lit-text={css(bar.litTextColour, '#FFF')}
>
  {#each titles as title (title.id)}
    {#if title.separator}
      <span class="rule" aria-hidden="true"></span>
    {:else}
      {@const icon = iconOf(title)}
      <div
        class="title"
        class:lit={open === title.id || lit === title.id}
        class:off={!title.enabled}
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
  .label u { text-decoration-thickness: 1px; text-underline-offset: 2px; }
  .rule { flex: 0 0 1px; margin: 4px 4px; background: currentColor; opacity: 0.25; }
  .icon { display: block; width: 1.1em; height: 1.1em; object-fit: contain; flex: 0 0 auto; }
  span.icon { background: currentColor; -webkit-mask: center / contain no-repeat; mask: center / contain no-repeat; }
</style>
