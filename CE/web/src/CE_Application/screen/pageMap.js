// The page map's model (sections/PageMap.svelte): which page each switch above the pads goes to,
// where the pages sit, and how an arrow between two of them is drawn. No DOM here, so the rules
// are tested without a browser (test/pageMap.test.js).
//
// A switch "goes to" a page when the first step of what a short press of it does is Show page
// (performanceCommands.json, id "page"): that is what the Controller's switch inspector and the
// map write, and what the keyboard's page strip names it by.

import { SWITCH_COUNT } from './screenLayout.js';

export { SWITCH_COUNT };

/** The switches that go to a page, every page: [{ from, to, index }], `index` the switch's 1..8.
    `to` is whatever the step names, a page that is gone included; `to === from` is a switch lit
    on its own page. */
export function pageSwitchEdges(pages) {
  const edges = [];
  for (const page of pages ?? []) {
    const mine = [];
    for (const slot of page?.slots ?? []) {
      if (slot?.kind !== 'switch' || !Number.isInteger(slot.index) || slot.index < 1 || slot.index > SWITCH_COUNT) continue;
      const first = Array.isArray(slot.commandSteps) ? slot.commandSteps[0] : null;
      if (first?.action === 'page' && first.target) mine.push({ from: page.pageId, to: first.target, index: slot.index });
    }
    edges.push(...mine.sort((a, b) => a.index - b.index));
  }
  return edges;
}

/** The switches most pages share, the usual result of "copy these switches to all pages": one
    switch going to one page from more than half of the pages, and from at least three. The map
    draws each as a badge on the page it goes to rather than an arrow from every page, which with
    eight pages would be 56 crossing lines. `{ shared: [{ index, to, from: [pageIds] }], rest }`,
    `rest` the edges no badge covers. */
export function sharedSwitches(pages, edges) {
  const count = (pages ?? []).length;
  const groups = new Map();
  for (const edge of edges ?? []) {
    const key = `${edge.index}>${edge.to}`;
    if (!groups.has(key)) groups.set(key, { index: edge.index, to: edge.to, from: [] });
    groups.get(key).from.push(edge.from);
  }
  const shared = [...groups.values()].filter((g) => g.from.length >= 3 && g.from.length * 2 > count)
    .sort((a, b) => a.index - b.index);
  const covered = new Set(shared.flatMap((g) => g.from.map((from) => `${from}/${g.index}>${g.to}`)));
  return { shared, rest: (edges ?? []).filter((e) => !covered.has(`${e.from}/${e.index}>${e.to}`)) };
}

/** The first switch on a page that does nothing yet, 1..8; 0 when every one does something. */
export function freeSwitch(page) {
  for (let index = 1; index <= SWITCH_COUNT; index += 1) {
    const slot = (page?.slots ?? []).find((s) => s?.kind === 'switch' && s.index === index);
    if (!slot || (!slot.assigned && !(slot.commandSteps?.length > 0))) return index;
  }
  return 0;
}

export const MAP_BOX = { w: 152, h: 72 };
export const MAP_GAP = { x: 96, y: 80 };
export const MAP_MARGIN = 32;
/** Above and below the rows: an arrow over a page between two others bows out of its row by up to
    about 45 pixels (a quarter of `bend` of four columns' length), and its label sits on the bow. */
export const MAP_MARGIN_Y = 64;

/** Where n pages sit: rows of up to four, in the pages' own order (the order Page ◀ ▶ walk),
    every other row shifted half a step so an arrow down a column does not pass through a box. */
export function pageMapLayout(count) {
  const n = Math.max(0, count | 0);
  const columns = Math.max(1, Math.min(4, n));
  const rows = Math.max(1, Math.ceil(n / columns));
  const stepX = MAP_BOX.w + MAP_GAP.x, stepY = MAP_BOX.h + MAP_GAP.y;
  const shift = rows > 1 ? Math.round(stepX / 2) : 0;
  const boxes = Array.from({ length: n }, (_, i) => {
    const row = Math.floor(i / columns);
    return { x: MAP_MARGIN + (i % columns) * stepX + (row % 2 ? shift : 0), y: MAP_MARGIN_Y + row * stepY, ...MAP_BOX };
  });
  return { boxes, width: 2 * MAP_MARGIN + (columns - 1) * stepX + MAP_BOX.w + shift, height: 2 * MAP_MARGIN_Y + (rows - 1) * stepY + MAP_BOX.h };
}

/** Where a line from a box's centre toward (x, y) leaves the box. */
export function boxEdgePoint(box, x, y) {
  const cx = box.x + box.w / 2, cy = box.y + box.h / 2;
  const dx = x - cx, dy = y - cy;
  if (!dx && !dy) return { x: cx, y: cy };
  const scale = Math.min(dx ? (box.w / 2) / Math.abs(dx) : Infinity, dy ? (box.h / 2) / Math.abs(dy) : Infinity);
  return { x: cx + dx * scale, y: cy + dy * scale };
}

/** An arrow from one box to another, bowed to its left by `bend` of its length (so the arrows
    there and back between two pages lie apart, and one along a row clears the boxes between):
    { path, labelX, labelY }, the label at the curve's middle. It starts and ends on the boxes'
    edges; the end stops two pixels short for the head. */
export function curvedArrow(from, to, bend = 0.12) {
  const ax = from.x + from.w / 2, ay = from.y + from.h / 2;
  const bx = to.x + to.w / 2, by = to.y + to.h / 2;
  const dx = bx - ax, dy = by - ay, length = Math.hypot(dx, dy) || 1;
  const cx = (ax + bx) / 2 + (dy / length) * length * bend;
  const cy = (ay + by) / 2 - (dx / length) * length * bend;
  const start = boxEdgePoint(from, cx, cy);
  const tip = boxEdgePoint(to, cx, cy);
  const back = Math.hypot(cx - tip.x, cy - tip.y) || 1;
  const end = { x: tip.x + ((cx - tip.x) / back) * 2, y: tip.y + ((cy - tip.y) / back) * 2 };
  const round = (v) => Math.round(v * 10) / 10;
  return {
    path: `M ${round(start.x)} ${round(start.y)} Q ${round(cx)} ${round(cy)} ${round(end.x)} ${round(end.y)}`,
    labelX: round(0.25 * start.x + 0.5 * cx + 0.25 * end.x),
    labelY: round(0.25 * start.y + 0.5 * cy + 0.25 * end.y),
  };
}
