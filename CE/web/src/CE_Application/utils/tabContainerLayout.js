// tabContainerLayout.js — pages, and a strip to switch between them.
//
// Two containers left in the backlog, and they are the same shape of problem: a Container that
// shows some of its children and not others. A tab container hides by PAGE, a scroll area hides by
// position, and both need the answer to be a model rather than a rendering trick — a child that is
// on another page must not be selectable, must not receive the pointer, and must not be exported
// as visible.
//
// `pageIndex` IS A BINDABLE PORT, which the design note called out and which is the whole reason
// this is worth building rather than faking with a Group and some visibility toggles: a footswitch
// changing the page is a real performance gesture, and it needs somewhere to send its value.
//
// PURE. Which children belong to which page is a property of the children; this file decides what
// that means.

const num = (value, fallback = 0) => (Number.isFinite(Number(value)) ? Number(value) : fallback);
const clampInt = (value, lo, hi) => Math.min(hi, Math.max(lo, Math.round(num(value, lo))));

/** The edges the strip can sit along, as tabGeometry's switch reads them; the first is the default. */
export const TAB_EDGES = ['top', 'bottom', 'left', 'right'];

export function tabConfig(control) {
  return control?._children?.TabContainer ?? {};
}

/**
 * The pages. Always at least one — a tab container with no pages is a container, and rendering it
 * as nothing at all would make its children unreachable with no way back.
 */
export function tabPages(control) {
  const pages = tabConfig(control).pages;
  if (Array.isArray(pages) && pages.length) return pages;
  return [{ id: 'p0', label: 'Page 1' }];
}

export function activePageIndex(control) {
  return clampInt(tabConfig(control).pageIndex ?? 0, 0, tabPages(control).length - 1);
}

export function activePageId(control) {
  return String(tabPages(control)[activePageIndex(control)]?.id ?? 'p0');
}

/**
 * Which page a child sits on.
 *
 * Read from the CHILD's Core, not from a list on the container. A list would go stale the moment
 * somebody deleted a control, and then a page would claim a child that no longer exists while the
 * child that replaced it belonged to nothing.
 *
 * A child with no page recorded belongs to the FIRST page rather than to none — that is what a
 * control dropped into the container before anybody thought about pages should do, and "invisible
 * on every page" is not a state a user can get out of.
 */
export function childPageId(child, control) {
  const declared = String(child?._children?.Core?.tabPageId ?? '').trim();
  if (!declared) return String(tabPages(control)[0]?.id ?? 'p0');
  return tabPages(control).some((page) => String(page.id) === declared)
    ? declared
    // A page that was deleted leaves its children orphaned. They come back on page one rather than
    // vanishing, because a control you cannot see and cannot reach is indistinguishable from a
    // control that was destroyed.
    : String(tabPages(control)[0]?.id ?? 'p0');
}

/**
 * The children that sit on one page, out of the container's own. What removing that page has to
 * decide about: they either move to the first page that is left, or go with it.
 */
export function childrenOnPage(control, pageId, children) {
  const wanted = String(pageId ?? '');
  return (children ?? []).filter((child) => childPageId(child, control) === wanted);
}

/**
 * A page taken out of the strip and put back somewhere else in it. `from` and `to` are places in
 * the list, counted from 0; either outside it, or the two the same, and nothing moves. The page
 * that was showing is still the one showing: `pageIndex` follows it. The controls on the pages do
 * not come into it, since each names its page by id.
 */
export function moveTabPage(pages, pageIndex, from, to) {
  const list = Array.isArray(pages) ? pages : [];
  const a = Math.round(num(from, -1)), b = Math.round(num(to, -1));
  const showing = clampInt(pageIndex ?? 0, 0, Math.max(0, list.length - 1));
  if (a < 0 || b < 0 || a >= list.length || b >= list.length || a === b) return { pages: list, pageIndex: showing, moved: false };
  const next = [...list];
  const [page] = next.splice(a, 1);
  next.splice(b, 0, page);
  return { pages: next, pageIndex: next.indexOf(list[showing]), moved: true };
}

export function isChildOnActivePage(child, control) {
  return childPageId(child, control) === activePageId(control);
}

/** Geometry: the tab strip along one edge, the page area filling what is left. */
export function tabGeometry(width, height, control) {
  const config = tabConfig(control);
  const w = Math.max(1, num(width, 0));
  const h = Math.max(1, num(height, 0));
  const stripSize = Math.max(0, num(config.stripSize, 26));
  const edge = String(config.edge ?? 'top');
  const showStrip = config.showStrip !== false;
  const strip = showStrip ? stripSize : 0;

  switch (edge) {
    case 'bottom':
      return { strip: { x: 0, y: h - strip, w, h: strip }, page: { x: 0, y: 0, w, h: h - strip }, edge, vertical: false };
    case 'left':
      return { strip: { x: 0, y: 0, w: strip, h }, page: { x: strip, y: 0, w: w - strip, h }, edge, vertical: true };
    case 'right':
      return { strip: { x: w - strip, y: 0, w: strip, h }, page: { x: 0, y: 0, w: w - strip, h }, edge, vertical: true };
    default:
      return { strip: { x: 0, y: 0, w, h: strip }, page: { x: 0, y: strip, w, h: h - strip }, edge, vertical: false,
        // A fixed width per tab, left-aligned, instead of the strip shared out equally. What it
        // buys is the rest of the strip: a page can put its own controls on the tab row
        // (the GAIA bank pages put their READ / STOP / CHECK there).
        ...(num(config.tabWidth, 0) > 0 ? { tabWidth: num(config.tabWidth, 0) } : {}),
        ...(config.appearance === 'buttons' ? { buttons: true, buttonGroupWidth: config.buttonGroupWidth,
          buttonHeight: config.buttonHeight, buttonGap: config.buttonGap, buttonMaxWidth: config.buttonMaxWidth,
          cycleButton: config.cycleButton === true, activeIndex: activePageIndex(control) } : {}) };
  }
}

/** One tab's rectangle in the strip. Equal widths — a tab strip is not a text layout engine. */
export function tabRect(geom, index, count) {
  const total = geom.cycleButton ? 1 : Math.max(1, count);
  if (geom.cycleButton) index = 0;
  if (geom.vertical) {
    const each = geom.strip.h / total;
    return { x: geom.strip.x, y: geom.strip.y + index * each, w: geom.strip.w, h: each };
  }
  const each = geom.tabWidth ? Math.min(geom.tabWidth, geom.strip.w / total) : geom.strip.w / total;
  if (geom.buttons) {
    const groupWidth = Math.min(geom.strip.w, Math.max(1, num(geom.buttonGroupWidth, geom.strip.w)));
    const cell = groupWidth / total;
    // 180px unless the container says otherwise: a row of page buttons meant to span the strip
    // (the GAIA's lower pages) sets a larger maximum instead of sitting as islands in wide cells.
    const w = Math.max(1, Math.min(num(geom.buttonMaxWidth, 180) || 180, cell - num(geom.buttonGap, 12)));
    const h = Math.max(1, Math.min(num(geom.buttonHeight, 20), geom.strip.h - (geom.buttonHeight ? 0 : 8)));
    return { x: geom.strip.x + geom.strip.w - groupWidth + index * cell + (cell - w) / 2,
      y: geom.strip.y + (geom.strip.h - h) / 2, w, h };
  }
  return { x: geom.strip.x + index * each, y: geom.strip.y, w: each, h: geom.strip.h };
}

/**
 * Where a tab's icon and its name go inside the tab's rectangle. With no icon the name is centred
 * in the tab, as it always was. With one, the icon sits at the left (after the lamp an instrument
 * tab has there) and the name is centred in what is left. A tab too narrow for both, or one with
 * no name, shows the icon alone in its middle: `label` is then false.
 */
export function tabIconLayout(rect, { hasIcon = false, hasLabel = true, lead = 8 } = {}) {
  const centre = { labelX: rect.x + rect.w / 2, label: hasLabel, icon: null };
  if (!hasIcon) return centre;
  const size = Math.max(8, Math.min(16, Math.min(rect.w, rect.h) - 10));
  const y = rect.y + (rect.h - size) / 2;
  const start = num(lead, 8);
  if (!hasLabel || rect.w < start + size + 34) {
    return { labelX: centre.labelX, label: false, icon: { x: rect.x + (rect.w - size) / 2, y, size } };
  }
  const textFrom = rect.x + start + size + 4;
  return { labelX: (textFrom + rect.x + rect.w - 4) / 2, label: true, icon: { x: rect.x + start, y, size } };
}

/** Which tab a point is on, or null. */
export function tabAtPoint(geom, px, py, count) {
  const x = num(px, -1);
  const y = num(py, -1);
  const { strip } = geom;
  if (x < strip.x || y < strip.y || x > strip.x + strip.w || y > strip.y + strip.h) return null;
  if (geom.buttons) {
    for (let i = 0; i < count; i++) {
      const r = tabRect(geom, i, count);
      if (x >= r.x && x <= r.x + r.w && y >= r.y && y <= r.y + r.h) return geom.cycleButton ? (geom.activeIndex + 1) % Math.max(1, count) : i;
    }
    return null;
  }
  const index = geom.vertical
    ? Math.floor(((y - strip.y) / strip.h) * count)
    : Math.floor((x - strip.x) / tabRect(geom, 0, count).w);
  return index >= 0 && index < count ? index : null;
}

/** Move to a page, clamped. Used by the strip, by a script, and by the bindable port. */
export function selectPage(control, index) {
  return clampInt(index, 0, tabPages(control).length - 1);
}

/** A name as a page is matched by it: case and punctuation aside, so "SOLO+LEGATO" is "solo-legato". */
const nameKey = (value) => String(value ?? '').toLowerCase().replace(/[^a-z0-9]+/g, '');

/**
 * The page a value arriving on the bindable port names, or null when it names none.
 *
 * A page whose label (or id) is the value comes first: the editor hears a choice parameter as the
 * choice's id ("lower"), so pages labelled as the synth names its choices (UPPER, LOWER) follow it
 * whatever the wire values are. Otherwise the value is the page's number, which is what the port
 * sends and what a player that decodes the wire value hears.
 */
export function pageIndexForValue(control, value) {
  const pages = tabPages(control);
  const named = nameKey(value);
  if (named) {
    const index = pages.findIndex((page) => nameKey(page?.label) === named || nameKey(page?.id) === named);
    if (index >= 0) return index;
  }
  if (typeof value === 'boolean') return selectPage(control, value ? 1 : 0);
  const number = Number(value);
  return value !== '' && value != null && Number.isFinite(number) ? selectPage(control, number) : null;
}

export function tabPorts(control, parameterTypes = null) {
  const types = parameterTypes ?? {};
  return [{
    id: 'pageIndex',
    label: 'Page',
    accepts: [types.INTEGER ?? 'integer', types.CHOICE ?? 'choice'].filter(Boolean),
    defaultBindingMode: 'onCommit',
  }];
}
