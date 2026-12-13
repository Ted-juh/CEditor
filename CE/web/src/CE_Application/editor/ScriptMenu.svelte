<script>
  /**
   * ScriptMenu — the menu ce.ui.menu() opens.
   *
   * IT LIVES INSIDE THE PANEL SURFACE, where the combobox's list already does, and not beside
   * ScriptDialog in the editor's shell. Two reasons. The player shows a panel through this surface
   * and nothing else, so a menu mounted in the editor would not exist in an exported plug-in. And
   * a menu is placed in the panel's own coordinates, at the pointer or under a control, which
   * inside the surface's transform are plain pixels whatever the zoom.
   *
   * The price is that it cannot reach past the panel: the surface clips. So a level that would
   * run off an edge opens the other way, and one taller than the panel scrolls.
   *
   * EVERY WAY OUT ANSWERS. A pick, Escape, a press anywhere else, the window losing focus: each
   * goes through answerMenu(), because the script that opened the menu is waiting in a callback
   * (stores/scriptUi.js).
   *
   * LEVELS. `open` is the row index opened at each level, so the levels shown are the top one and
   * one more for each entry. `active` is the highlighted row of each shown level. A level is laid
   * out once it has been measured: beside its parent row, or where utils/menuPlacement.js finds
   * it covers least when there is no room beside it.
   */
  import { placeSubmenu } from '../utils/menuPlacement.js';
  import { tick } from 'svelte';
  import Check from 'lucide-svelte/icons/check';
  import ChevronRight from 'lucide-svelte/icons/chevron-right';
  import { scriptMenu, answerMenu } from '../stores/scriptUi.js';
  import { storedIcons } from '../stores/appSettings.js';
  import { documentIcons, resolveIcon } from '../utils/documentIcons.js';

  // A row's icon is one of the icon library's, by id or by name: the same lookup a button's icon
  // goes through, so a panel that carries its icons shows them here too. A vector icon is drawn
  // in the row's own colour, and so greys with a row that is off; a photograph is shown as it is.
  function iconOf(item) {
    const icon = item?.icon ? resolveIcon({ assetId: item.icon, name: item.icon }, $storedIcons, $documentIcons) : null;
    if (!icon?.dataUrl) return null;
    const vector = icon.isVector === true || /^data:image\/svg/.test(icon.dataUrl);
    return { url: icon.dataUrl, vector };
  }

  // `onstep(direction)` is asked when Left or Right has nowhere to go inside the menu: the surface
  // moves along a bar of menu buttons, and says whether it did.
  // `theme` is what the panel's control set makes of a menu (utils/menuTheme.js), or null for the
  // menu's own look. A menu's own accent wins over the set's: that one is the author's.
  // `onkeyboardback(element)` is told when the keys closed the menu and the focus is back on
  // `element`: whatever opened the menu, the keyboard is what was last used on it.
  let { surface = null, scale = 1, panelWidth = 0, panelHeight = 0, onstep = null, onkeyboardback = null, theme = null } = $props();

  const EDGE = 4;      // how close to the panel's edge a level may come
  const OVERLAP = 3;   // how far a submenu sits over its parent, so the two read as one thing

  let open = $state([]);
  let active = $state([-1]);
  let places = $state([]);       // [{ left, top, maxHeight }] per shown level, once measured
  let levelEls = $state([]);
  let typed = '';
  let typedAt = 0;
  // A menu a key opened may appear under a pointer that is only resting there, and the browser
  // reports that as the pointer entering a row. Until the pointer moves it has not chosen anything.
  let pointerQuiet = false;
  // A menu opened by a press that is still down (a menu button that opens on press): the button
  // going up over a row picks it, so one press, a drag and a release choose a row.
  let pressHeld = false;
  let returnFocus = null;
  // The last thing done in the open menu was a key, not a press: what gets the focus back then
  // has it from the keyboard.
  let keyed = false;

  /** The rows of each shown level, top level first. */
  let levels = $derived.by(() => {
    const menu = $scriptMenu;
    if (!menu) return [];
    const out = [menu.items];
    for (const index of open) {
      const next = out.at(-1)[index]?.items;
      if (!next?.length) break;
      out.push(next);
    }
    return out;
  });

  // A new menu starts closed up, with nothing highlighted until a key or the pointer says where.
  let shownId = null;
  $effect(() => {
    const id = $scriptMenu?.id ?? null;
    if (id === shownId) return;
    const was = shownId;
    shownId = id;
    open = [];
    active = [-1];
    places = [];
    typed = '';
    pointerQuiet = false;
    pressHeld = id != null && $scriptMenu.press === true;
    if (id != null && was == null) returnFocus = typeof document !== 'undefined' ? document.activeElement : null;
    if (id != null) keyed = $scriptMenu.keyboard === true;
    if (id != null && $scriptMenu.keyboard) {
      // From the keyboard the first row is lit, as it is in any menu a key opened; and a menu
      // button's menu gives the keyboard back to its button, which along a bar is not where it began.
      active = [$scriptMenu.items.findIndex(pickable)];
      pointerQuiet = true;
      const owner = $scriptMenu.owner && surface
        ? surface.querySelector(`[data-control-id="${CSS.escape($scriptMenu.owner)}"]`) : null;
      if (owner && typeof owner.focus === 'function') returnFocus = owner;
    }
    if (id == null) {
      // Back to what had the focus, so a menu opened from the keyboard leaves the keyboard where it was.
      const back = returnFocus;
      returnFocus = null;
      if (back?.isConnected && typeof back.focus === 'function') {
        back.focus({ preventScroll: true });
        if (keyed) onkeyboardback?.(back);
      }
      keyed = false;
    }
  });

  const pickable = (item) => !!item && !item.separator && item.enabled;

  /** A point in the panel's coordinates from one on the screen. */
  function toPanel(clientX, clientY) {
    const box = surface?.getBoundingClientRect?.();
    const s = scale || 1;
    return box ? { x: (clientX - box.left) / s, y: (clientY - box.top) / s } : { x: 0, y: 0 };
  }

  /** Where the top level goes: under its control, or at its point. */
  function anchorOfMenu(menu) {
    if (menu.at?.controlId != null && surface) {
      const whole = surface.querySelector(`[data-control-id="${CSS.escape(String(menu.at.controlId))}"]`);
      // A Menu Bar's menu hangs under its title, not under the whole bar.
      const el = menu.at.part ? (whole?.querySelector(`[data-menubar-item="${CSS.escape(String(menu.at.part))}"]`) ?? whole) : whole;
      const box = el?.getBoundingClientRect?.();
      if (box) {
        const from = toPanel(box.left, box.top);
        const to = toPanel(box.right, box.bottom);
        return { x: from.x, y: to.y + 2, flipY: from.y - 2, minWidth: to.x - from.x };
      }
    }
    return { x: Number(menu.at?.x) || 0, y: Number(menu.at?.y) || 0, flipY: null, minWidth: 0 };
  }

  let anchor = $derived($scriptMenu ? anchorOfMenu($scriptMenu) : null);
  let topMinWidth = $derived(Math.max($scriptMenu?.width ?? 0, anchor?.minWidth ?? 0));

  // Lay the levels out once they are in the page and can be measured. Sizes read from the element
  // are the panel's own pixels: offsetWidth does not see the surface's transform.
  $effect(() => {
    const menu = $scriptMenu;
    const count = levels.length;
    if (!menu || !count) return;
    open; anchor;
    tick().then(() => {
      if ($scriptMenu?.id !== menu.id) return;
      const next = [];
      const maxHeight = Math.max(40, panelHeight - EDGE * 2);
      for (let level = 0; level < count; level += 1) {
        const el = levelEls[level];
        if (!el) break;
        const width = el.offsetWidth;
        const height = Math.min(el.scrollHeight, maxHeight);
        let left;
        let top;
        if (level === 0) {
          left = anchor.x;
          top = anchor.y;
          // Under a control with no room below: above it. At a point: up from the point.
          if (top + height > panelHeight - EDGE) top = (anchor.flipY ?? anchor.y) - height;
          if (left + width > panelWidth - EDGE) left = panelWidth - EDGE - width;
        } else {
          // Beside its row where there is room, and otherwise where it covers least of what is
          // showing and none of the rows that led here (utils/menuPlacement.js).
          const boxes = [];
          const rows = [];
          for (let up = 0; up < level; up += 1) {
            const upEl = levelEls[up];
            const box = { left: next[up].left, top: next[up].top, width: upEl.offsetWidth, height: Math.min(upEl.scrollHeight, maxHeight) };
            const row = upEl.querySelector(`[data-row="${open[up]}"]`);
            boxes.push(box);
            rows.push(row ? { left: box.left + row.offsetLeft, top: box.top + row.offsetTop - upEl.scrollTop, width: row.offsetWidth, height: row.offsetHeight } : null);
          }
          ({ left, top } = placeSubmenu({ size: { width, height }, levels: boxes, rows, panel: { width: panelWidth, height: panelHeight }, edge: EDGE, overlap: OVERLAP }));
        }
        next.push({ left: Math.max(EDGE, left), top: Math.max(EDGE, top), maxHeight });
      }
      places = next;
    });
  });

  // The lit row of each level: a label that is cut short there travels. Measured in the page, as
  // only the page knows whether a label fits.
  $effect(() => {
    active; open; places;
    tick().then(() => {
      for (const el of levelEls) {
        if (!el) continue;
        for (const label of el.querySelectorAll('.label.travels')) label.classList.remove('travels');
        const label = el.querySelector('.menu-row.on .label, .menu-row.open .label');
        const over = label ? label.scrollWidth - label.clientWidth : 0;
        if (over > 1) {
          label.style.setProperty('--travel', `${-over}px`);
          label.style.setProperty('--travel-time', `${Math.max(1.5, over / 30)}s`);
          label.classList.add('travels');
        }
      }
    });
  });

  function setActive(level, index) {
    const next = active.slice(0, level + 1);
    while (next.length <= level) next.push(-1);
    next[level] = index;
    active = next;
  }

  /** Show the submenu of a row, or close whatever is open below this level. */
  function openRow(level, index, { enter = false } = {}) {
    const item = levels[level]?.[index];
    if (pickable(item) && item.items?.length) {
      open = [...open.slice(0, level), index];
      setActive(level, index);
      if (enter) active = [...active.slice(0, level + 1), item.items.findIndex(pickable)];
    } else {
      open = open.slice(0, level);
      setActive(level, index);
    }
  }

  function pick(level, index) {
    const item = levels[level]?.[index];
    if (!pickable(item)) return;
    if (item.items?.length) { openRow(level, index, { enter: true }); return; }
    answerMenu(item, $scriptMenu.id);
  }

  /** The next row a key can land on, going `step` from `from`, wrapping. -1 when there is none. */
  function stepFrom(rows, from, step) {
    for (let n = 1; n <= rows.length; n += 1) {
      const index = (((from + step * n) % rows.length) + rows.length) % rows.length;
      if (pickable(rows[index])) return index;
    }
    return -1;
  }

  function reveal(level, index) {
    tick().then(() => levelEls[level]?.querySelector(`[data-row="${index}"]`)?.scrollIntoView?.({ block: 'nearest' }));
  }

  function onKeydown(event) {
    if (!$scriptMenu) return;
    const level = levels.length - 1;
    const rows = levels[level];
    const at = active[level] ?? -1;
    const key = event.key;
    let used = true;
    if (key === 'Escape') answerMenu(undefined, $scriptMenu.id);
    else if (key === 'ArrowDown' || key === 'ArrowUp') {
      const step = key === 'ArrowDown' ? 1 : -1;
      const next = stepFrom(rows, at < 0 && step < 0 ? 0 : at, step);
      if (next >= 0) { setActive(level, next); reveal(level, next); }
    } else if (key === 'Home' || key === 'End') {
      const next = key === 'Home' ? stepFrom(rows, -1, 1) : stepFrom(rows, 0, -1);
      if (next >= 0) { setActive(level, next); reveal(level, next); }
    } else if (key === 'ArrowRight') {
      if (pickable(rows[at]) && rows[at].items?.length) openRow(level, at, { enter: true });
      else onstep?.(1);
    } else if (key === 'ArrowLeft') {
      if (level > 0) { open = open.slice(0, level - 1); active = active.slice(0, level); }
      else onstep?.(-1);
    } else if (key === 'Enter' || key === ' ') {
      if (at >= 0) pick(level, at);
    } else if (key === 'Tab') {
      answerMenu(undefined, $scriptMenu.id);
    } else if (key.length === 1 && !event.ctrlKey && !event.metaKey && !event.altKey) {
      // Letters go to the next row that starts with what was typed; a pause starts the word again.
      const now = Date.now();
      typed = now - typedAt > 700 ? key.toLowerCase() : typed + key.toLowerCase();
      typedAt = now;
      const starts = (index) => pickable(rows[index]) && rows[index].label.toLowerCase().startsWith(typed);
      let found = -1;
      for (let n = typed.length > 1 ? 0 : 1; n <= rows.length && found < 0; n += 1) {
        const index = (((at < 0 ? -1 : at) + n) % rows.length + rows.length) % rows.length;
        if (starts(index)) found = index;
      }
      if (found >= 0) { setActive(level, found); reveal(level, found); }
    } else used = false;
    if (used) {
      keyed = true;
      // The menu has the keyboard while it is open: the panel's shortcuts and the control under it
      // must not act on a key that moved a highlight.
      event.preventDefault();
      event.stopImmediatePropagation();
    }
  }

  function onPointerDown(event) {
    if (!$scriptMenu) return;
    keyed = false;
    if (event.target?.closest?.('.script-menu')) return;
    answerMenu(undefined, $scriptMenu.id);
  }

  $effect(() => {
    if (!$scriptMenu || typeof window === 'undefined') return;
    const blur = () => answerMenu(undefined);
    // The button came up somewhere: the press that opened the menu is over.
    const released = () => { pressHeld = false; };
    // Capture, so the menu hears a key before the panel's own handlers and a press before the
    // control under it takes the pointer.
    window.addEventListener('keydown', onKeydown, true);
    window.addEventListener('pointerdown', onPointerDown, true);
    window.addEventListener('blur', blur);
    window.addEventListener('pointerup', released);
    return () => {
      window.removeEventListener('keydown', onKeydown, true);
      window.removeEventListener('pointerdown', onPointerDown, true);
      window.removeEventListener('blur', blur);
      window.removeEventListener('pointerup', released);
    };
  });
</script>

{#if $scriptMenu}
  {#each levels as rows, level (level)}
    {@const place = places[level]}
    <div
      class="script-menu"
      class:placed={!!place}
      class:compact={$scriptMenu.density === 'compact'}
      class:roomy={$scriptMenu.density === 'roomy'}
      role="menu"
      tabindex="-1"
      aria-label={level === 0 ? ($scriptMenu.title || 'Menu') : (levels[level - 1][open[level - 1]]?.label ?? 'Menu')}
      data-level={level}
      bind:this={levelEls[level]}
      style:left={`${place?.left ?? 0}px`}
      style:top={`${place?.top ?? 0}px`}
      style:max-height={`${place?.maxHeight ?? Math.max(40, panelHeight - EDGE * 2)}px`}
      style:min-width={level === 0 && topMinWidth ? `${topMinWidth}px` : null}
      style:--menu-accent={$scriptMenu.accent || theme?.accent || null}
      style:--menu-bg={theme?.bg ?? null}
      style:--menu-text={theme?.text ?? null}
      style:--menu-dim={theme?.dim ?? null}
      style:--menu-off={theme?.off ?? null}
      style:--menu-border={theme?.border ?? null}
      style:--menu-rule={theme?.rule ?? null}
      style:--menu-danger={theme?.danger ?? null}
      style:--menu-radius={theme ? `${theme.radius}px` : null}
      style:--menu-row-radius={theme ? `${Math.max(0, theme.radius - 2)}px` : null}
      style:font-family={theme?.font ? `'${theme.font}', 'IBM Plex Sans', system-ui, sans-serif` : null}
      data-themed={theme ? (theme.light ? 'light' : 'dark') : undefined}
      oncontextmenu={(event) => event.preventDefault()}
    >
      {#if level === 0 && $scriptMenu.title}
        <div class="menu-title">{$scriptMenu.title}</div>
      {/if}
      {#each rows as item, index (index)}
        {#if item.separator}
          <div class="menu-rule" role="separator"></div>
        {:else}
          {@const icon = item.checked ? null : iconOf(item)}
          <!-- svelte-ignore a11y_click_events_have_key_events -->
          <div
            class="menu-row"
            class:on={active[level] === index}
            class:open={open[level] === index}
            class:off={!item.enabled}
            class:danger={item.danger}
            role={item.checked ? 'menuitemcheckbox' : 'menuitem'}
            aria-checked={item.checked ? 'true' : undefined}
            aria-disabled={!item.enabled}
            aria-haspopup={item.items?.length ? 'menu' : undefined}
            aria-expanded={item.items?.length ? open[level] === index : undefined}
            tabindex="-1"
            data-row={index}
            data-id={item.id}
            onpointerenter={() => { if (!pointerQuiet) openRow(level, index); }}
            onpointermove={() => { if (pointerQuiet) { pointerQuiet = false; openRow(level, index); } }}
            onclick={(event) => { event.stopPropagation(); pick(level, index); }}
            onpointerup={(event) => { if (pressHeld && event.button === 0) { pressHeld = false; if (!item.items?.length) pick(level, index); } }}
          >
            <span class="tick" aria-hidden="true">
              {#if item.checked}<Check size={13} />
              {:else if icon?.vector}<span class="row-icon" style={`-webkit-mask-image:url("${icon.url}");mask-image:url("${icon.url}");`}></span>
              {:else if icon}<img class="row-icon" src={icon.url} alt="" />{/if}
            </span>
            <span class="label"><span class="label-text">{item.label}</span></span>
            {#if item.hint}<span class="hint">{item.hint}</span>{/if}
            {#if item.items?.length}<span class="more" aria-hidden="true"><ChevronRight size={13} /></span>{/if}
          </div>
        {/if}
      {/each}
    </div>
  {/each}
{/if}

<style>
  .script-menu {
    position: absolute;
    /* Above the combobox's list (10000): a menu opened over one must not open under it. */
    z-index: 10010;
    box-sizing: border-box;
    min-width: 120px;
    max-width: 320px;
    overflow-y: auto;
    padding: 4px;
    border: 1px solid var(--menu-border, #4A4A4A);
    border-radius: var(--menu-radius, 6px);
    background: var(--menu-bg, #202020);
    box-shadow: 0 10px 24px rgba(0, 0, 0, 0.42);
    color: var(--menu-text, #E5E5E5);
    font: 400 12px/1.3 'IBM Plex Sans', system-ui, sans-serif;
    cursor: default;
    user-select: none;
    outline: none;
    /* Drawn where it will be measured, and shown once it has a place: no flash at the corner. */
    visibility: hidden;
  }
  .script-menu.placed { visibility: visible; }

  .menu-title {
    padding: 3px 8px 5px;
    color: var(--menu-dim, #9AA5B1);
    font-size: 11px;
    letter-spacing: 0.02em;
    white-space: nowrap;
    overflow: hidden;
    text-overflow: ellipsis;
  }

  .menu-rule { height: 1px; margin: 4px 2px; background: var(--menu-rule, #3A3A3A); }

  .menu-row {
    display: grid;
    grid-template-columns: 16px minmax(0, 1fr) auto auto;
    align-items: center;
    column-gap: 4px;
    min-height: 24px;
    padding: 2px 6px 2px 4px;
    border-radius: var(--menu-row-radius, 4px);
    white-space: nowrap;
  }
  /* Row sizes: compact for a small panel, roomy for a finger. */
  .script-menu.compact { font-size: 11px; padding: 3px; }
  .script-menu.compact .menu-row { min-height: 19px; padding-top: 1px; padding-bottom: 1px; }
  .script-menu.compact .menu-rule { margin: 3px 2px; }
  .script-menu.roomy { font-size: 13px; }
  .script-menu.roomy .menu-row { box-sizing: border-box; min-height: 32px; padding: 4px 10px 4px 6px; column-gap: 6px; }
  .script-menu.roomy .menu-rule { margin: 6px 2px; }

  .menu-row.on, .menu-row.open { background: color-mix(in srgb, var(--menu-accent, #5B9BD5) 24%, transparent); }
  .tick :global(svg) { color: var(--menu-accent, currentColor); }
  .menu-row.off { color: var(--menu-off, #7A7A7A); }
  .menu-row.off.on { background: transparent; }
  .menu-row.danger:not(.off) { color: var(--menu-danger, #FF8A80); }

  .tick, .more { display: flex; align-items: center; justify-content: center; }
  .row-icon { display: block; width: 14px; height: 14px; object-fit: contain; }
  span.row-icon {
    background: currentColor;
    -webkit-mask: center / contain no-repeat;
    mask: center / contain no-repeat;
  }
  .label { overflow: hidden; text-overflow: ellipsis; }
  /* A label too long for the menu is cut with an ellipsis; on the lit row it travels to its end and
     back instead, so it can be read (see the effect that measures it). */
  .label:global(.travels) { text-overflow: clip; }
  .label:global(.travels) .label-text { display: inline-block; animation: label-travel var(--travel-time, 3s) ease-in-out 0.5s infinite alternate; }
  @keyframes label-travel { from { transform: translateX(0); } to { transform: translateX(var(--travel, 0px)); } }
  @media (prefers-reduced-motion: reduce) { .label:global(.travels) .label-text { animation: none; } }
  .hint { margin-left: 14px; color: var(--menu-dim, #8E99A5); font-size: 11px; }
  .more { color: var(--menu-dim, #9AA5B1); }
</style>
