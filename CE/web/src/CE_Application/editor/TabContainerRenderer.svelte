<script>
  // Tab Container — the strip. The PAGE is drawn by the container's own children rendering, which
  // is why this file draws only the tabs: the page area is a normal container and every layout,
  // selection and drag behaviour that already works there keeps working.
  //
  // Which children are on the active page is decided in `tabContainerLayout.js` and applied where
  // children are laid out, not here — a renderer that hid children itself would leave them
  // selectable, draggable and exportable while invisible.
  import { activePageIndex, tabGeometry, tabIconLayout, tabPages, tabRect } from '../utils/tabContainerLayout.js';
  import { storedIcons } from '../stores/appSettings.js';
  import { documentIcons, resolveIcon } from '../utils/documentIcons.js';

  let { control = null, width = 0, height = 0 } = $props();

  function css(hex, fallback = 'rgba(255,255,255,0.9)') {
    const s = String(hex ?? '').replace(/^#/, '').trim();
    if (/^[0-9a-fA-F]{8}$/.test(s)) {
      const a = parseInt(s.slice(0, 2), 16) / 255;
      return `rgba(${parseInt(s.slice(2, 4), 16)},${parseInt(s.slice(4, 6), 16)},${parseInt(s.slice(6, 8), 16)},${a})`;
    }
    return fallback;
  }

  let cfg = $derived(control?._children?.TabContainer ?? {});
  let pages = $derived(tabPages(control));
  let geom = $derived(tabGeometry(width, height, control));
  let active = $derived(activePageIndex(control));

  let stripCss = $derived(css(cfg.stripColour, 'rgba(27,27,32,1)'));
  let tabCss = $derived(css(cfg.tabColour, 'rgba(38,38,46,1)'));
  let activeCss = $derived(css(cfg.activeTabColour, 'rgba(58,90,128,1)'));
  let labelCss = $derived(css(cfg.labelColour, 'rgba(185,185,185,1)'));
  let activeLabelCss = $derived(css(cfg.activeLabelColour, 'rgba(255,255,255,1)'));
  let buttons = $derived(cfg.appearance === 'buttons');
  let instrument = $derived(cfg.appearance === 'instrument' || buttons);
  let accentCss = $derived(css(cfg.accentColour, 'rgba(226,165,44,1)'));

  // A page's icon, from the library or carried in the document, as a menu row's is (MenuBarRenderer).
  function iconOf(page) {
    const icon = page?.icon || page?.iconName ? resolveIcon({ assetId: page.icon, name: page.iconName }, $storedIcons, $documentIcons) : null;
    if (!icon?.dataUrl) return null;
    return { url: icon.dataUrl, vector: icon.isVector === true || /^data:image\/svg/.test(icon.dataUrl) };
  }
  // Each tab that is drawn: its rectangle, its icon, and where the two things on it go.
  let tabs = $derived(pages.map((page, index) => {
    if (cfg.cycleButton && index !== active) return null;
    const rect = tabRect(geom, index, pages.length);
    const icon = iconOf(page);
    const name = page.label ?? `Page ${index + 1}`;
    return { page, index, rect, icon, name,
      at: tabIconLayout(rect, { hasIcon: !!icon, hasLabel: String(name).trim() !== '', lead: instrument && !buttons ? 22 : 8 }) };
  }).filter(Boolean));
</script>

{#if cfg.showStrip !== false}
  <svg class="tabs" viewBox={`0 0 ${Math.max(1, width)} ${Math.max(1, height)}`} width={width} height={height} aria-hidden="true">
    <rect x={geom.strip.x} y={geom.strip.y} width={geom.strip.w} height={geom.strip.h} fill={stripCss} />
    {#each tabs as { page, index, rect, at, name } (page.id ?? index)}
      <rect
        x={rect.x + 1} y={rect.y + 1} width={Math.max(1, rect.w - 2)} height={Math.max(1, rect.h - 2)}
        rx={instrument ? 4 : 3}
        fill={index === active ? activeCss : tabCss}
        stroke={instrument ? (index === active ? accentCss : '#48545c') : 'none'}
        stroke-width={instrument ? 1 : 0}
      />
      {#if instrument && !buttons}
        <path d={`M ${rect.x + 7} ${rect.y + 3} H ${rect.x + rect.w - 7}`} stroke="#ffffff" stroke-opacity="0.12" />
        <circle cx={rect.x + 13} cy={rect.y + rect.h / 2} r={2.5}
          fill={index === active ? accentCss : '#13191d'} stroke={index === active ? '#ffe1a0' : '#63717a'} stroke-width="0.7" />
        {#if index === active}
          <path d={`M ${rect.x + 7} ${rect.y + rect.h - 3} H ${rect.x + rect.w - 7}`} stroke={accentCss} stroke-width="2" />
        {/if}
      {/if}
      {#if at.label}
      <text
        x={at.labelX} y={rect.y + rect.h / 2 + 3.5}
        fill={index === active ? activeLabelCss : labelCss}
        font-size={cfg.labelSize ?? Math.min(11, rect.h * 0.5)}
        font-weight={instrument ? 600 : undefined}
        letter-spacing={instrument ? '1.2' : undefined}
        style:font-family={instrument ? 'Arial, sans-serif' : undefined}
        text-anchor="middle"
      >{name}</text>
      {/if}
    {/each}
  </svg>
  <!-- The icons, over the strip: a vector one takes the tab's label colour, a picture is itself. -->
  {#each tabs as { page, index, at, icon } (page.id ?? index)}
    {#if icon && at.icon}
      {@const box = `left:${at.icon.x}px;top:${at.icon.y}px;width:${at.icon.size}px;height:${at.icon.size}px;`}
      {#if icon.vector}
        <span class="tab-icon" data-tab-icon={index} aria-hidden="true"
          style={`${box}background:${index === active ? activeLabelCss : labelCss};-webkit-mask-image:url("${icon.url}");mask-image:url("${icon.url}");`}></span>
      {:else}
        <img class="tab-icon" data-tab-icon={index} src={icon.url} alt="" style={box} />
      {/if}
    {/if}
  {/each}
{/if}

<style>
  .tabs { display: block; position: absolute; inset: 0; pointer-events: none; }
  text { font-family: inherit; user-select: none; }
  .tab-icon { position: absolute; display: block; object-fit: contain; pointer-events: none; }
  span.tab-icon { -webkit-mask: center / contain no-repeat; mask: center / contain no-repeat; }
</style>
