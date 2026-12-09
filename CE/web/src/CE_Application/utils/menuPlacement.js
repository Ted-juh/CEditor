// menuPlacement.js — where a submenu goes (editor/ScriptMenu.svelte).
//
// A submenu opens to the right of the row it belongs to. In a panel with no room there it used to
// go to the left of its parent and stop at that, which three levels down in a narrow panel is on
// top of the level before the parent: the rows the pointer came along were under the new one.
//
// So a place is chosen rather than assumed. Four are tried: right of the parent, left of it, under
// the row and above it. Each is moved into the panel first. One that fits where it was put and
// touches no level but its parent's edge is taken at once, in that order. Otherwise the one that
// covers least of the levels already showing wins, and a place over a row that is open (the path
// to this submenu) loses to any that is not: what is covered then is rows nobody is on.
//
// Pure: rectangles in, a point out. All in the panel's own pixels.

const area = (a, b) => Math.max(0, Math.min(a.left + a.width, b.left + b.width) - Math.max(a.left, b.left))
  * Math.max(0, Math.min(a.top + a.height, b.top + b.height) - Math.max(a.top, b.top));

/**
 * @param {object} o
 * @param {{ width: number, height: number }} o.size  the submenu
 * @param {{ left: number, top: number, width: number, height: number }[]} o.levels  the levels
 *        showing, top level first; the last is the parent
 * @param {({ left: number, top: number, width: number, height: number } | null)[]} o.rows  the
 *        open row of each of those levels; the last is the row this submenu belongs to
 * @param {{ width: number, height: number }} o.panel
 * @param {number} [o.edge]     how close to the panel's edge it may come
 * @param {number} [o.overlap]  how far it laps over its parent's edge
 * @returns {{ left: number, top: number, side: 'right' | 'left' | 'below' | 'above' }}
 */
export function placeSubmenu({ size, levels, rows, panel, edge = 4, overlap = 4 }) {
  const parent = levels.at(-1);
  const row = rows.at(-1) ?? { left: parent.left, top: parent.top, width: parent.width, height: 0 };
  const inPanel = (left, top) => ({
    left: Math.max(edge, Math.min(left, panel.width - edge - size.width)),
    top: Math.max(edge, Math.min(top, panel.height - edge - size.height)),
  });
  const beside = row.top - 4;
  const inset = Math.min(16, Math.max(0, parent.width - 24));
  const tries = [
    ['right', parent.left + parent.width - overlap, beside],
    ['left', parent.left - size.width + overlap, beside],
    ['below', parent.left + inset, row.top + row.height],
    ['above', parent.left + inset, row.top - size.height],
  ];
  let best = null;
  for (const [side, wantLeft, wantTop] of tries) {
    const at = inPanel(wantLeft, wantTop);
    const box = { ...at, width: size.width, height: size.height };
    const moved = Math.abs(at.left - wantLeft) > 0.5 || (side !== 'right' && side !== 'left' && Math.abs(at.top - wantTop) > 0.5);
    // What it lies over. Lapping its parent's edge is how a submenu sits beside it, and is not counted.
    let covered = 0;
    levels.forEach((level, index) => {
      const lap = area(box, level);
      const sliver = level === parent && (side === 'right' || side === 'left') && !moved ? overlap * Math.min(size.height, level.height) : 0;
      covered += Math.max(0, lap - sliver);
      if (rows[index] && area(box, rows[index]) > 0) covered += 1e9;   // over the way here
    });
    if (!moved && covered === 0) return { ...at, side };
    if (!best || covered < best.covered) best = { ...at, side, covered };
  }
  return { left: best.left, top: best.top, side: best.side };
}
