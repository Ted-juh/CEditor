// Where a submenu goes: utils/menuPlacement.js.
import test from 'node:test';
import assert from 'node:assert/strict';
import { placeSubmenu } from '../src/CE_Application/utils/menuPlacement.js';

const size = { width: 120, height: 60 };
const rowOf = (level, n) => ({ left: level.left + 4, top: level.top + 4 + n * 24, width: level.width - 8, height: 24 });

test('with room at the right a submenu sits beside its row, lapping its parent\'s edge', () => {
  const top = { left: 20, top: 40, width: 120, height: 80 };
  const at = placeSubmenu({ size, levels: [top], rows: [rowOf(top, 1)], panel: { width: 600, height: 400 } });
  assert.deepEqual(at, { left: 136, top: 64, side: 'right' });
});

test('with none at the right it goes to the left of its parent', () => {
  const top = { left: 470, top: 40, width: 120, height: 80 };
  const at = placeSubmenu({ size, levels: [top], rows: [rowOf(top, 0)], panel: { width: 600, height: 400 } });
  assert.deepEqual(at, { left: 354, top: 40, side: 'left' });
});

test('three levels down in a narrow panel it does not go over the rows that led to it', () => {
  // The top level, its submenu to the right reaching the panel's edge, and a third level: the
  // right has no room, and the left is the top level, whose open row is beside the parent's.
  const top = { left: 110, top: 50, width: 120, height: 80 };
  const second = { left: 226, top: 50, width: 120, height: 56 };
  const rows = [rowOf(top, 0), rowOf(second, 0)];
  const at = placeSubmenu({ size, levels: [top, second], rows, panel: { width: 350, height: 300 } });
  assert.equal(at.side, 'below', 'under its row, over rows nobody is on');
  assert.equal(at.top, rows[1].top + rows[1].height);
  assert.ok(at.left >= second.left && at.left + size.width <= 350 - 4, "inside the panel, within its parent");
  const over = (r) => at.left < r.left + r.width && at.left + size.width > r.left && at.top < r.top + r.height && at.top + size.height > r.top;
  assert.equal(over(rows[0]), false);
  assert.equal(over(rows[1]), false);
});

test('at the foot of the panel a place under the row is above it instead', () => {
  const top = { left: 110, top: 200, width: 120, height: 90 };
  const second = { left: 226, top: 230, width: 120, height: 62 };
  const rows = [rowOf(top, 1), rowOf(second, 1)];
  const at = placeSubmenu({ size, levels: [top, second], rows, panel: { width: 350, height: 300 } });
  assert.equal(at.side, 'above');
  assert.equal(at.top + size.height, rows[1].top);
});

test('it is always inside the panel, whatever it has to cover', () => {
  const top = { left: 4, top: 4, width: 92, height: 92 };
  const at = placeSubmenu({ size: { width: 90, height: 90 }, levels: [top], rows: [rowOf(top, 1)], panel: { width: 100, height: 100 } });
  assert.ok(at.left >= 4 && at.left + 90 <= 96 && at.top >= 4 && at.top + 90 <= 96, JSON.stringify(at));
});
