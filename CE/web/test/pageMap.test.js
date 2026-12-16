// The page map (src/CE_Application/screen/pageMap.js, drawn by sections/PageMap.svelte): which page
// each switch above the pads goes to, where the pages sit, and the arrows between them.
import test from 'node:test';
import assert from 'node:assert/strict';
import { pageSwitchEdges, sharedSwitches, freeSwitch, pageMapLayout, boxEdgePoint, curvedArrow, MAP_BOX, MAP_MARGIN, MAP_MARGIN_Y } from '../src/CE_Application/screen/pageMap.js';

const goTo = (index, target) => ({ kind: 'switch', index, assigned: false, commandSteps: [{ action: 'page', when: 'now', target }] });

test('a switch whose short press starts on Show page is an arrow from its page', () => {
  const pages = [
    { pageId: 'flt', slots: [goTo(4, 'amp'), goTo(1, 'osc'), { kind: 'pad', index: 1, commandSteps: [{ action: 'page', target: 'fx' }] }] },
    { pageId: 'osc', slots: [goTo(2, 'flt'), { kind: 'switch', index: 3, commandSteps: [{ action: 'nextSong' }, { action: 'page', target: 'flt' }] }] },
    { pageId: 'amp', slots: [goTo(9, 'flt'), goTo(1, 'gone')] },
  ];
  assert.deepEqual(pageSwitchEdges(pages), [
    { from: 'flt', to: 'osc', index: 1 }, { from: 'flt', to: 'amp', index: 4 },
    { from: 'osc', to: 'flt', index: 2 },
    { from: 'amp', to: 'gone', index: 1 },
  ], 'in page order, by switch; a pad is not a switch, a page later in a sequence is not where it goes, and there is no ninth switch');
  assert.deepEqual(pageSwitchEdges(undefined), []);
});

test('a new arrow takes the first switch that does nothing yet', () => {
  assert.equal(freeSwitch({ slots: [] }), 1);
  assert.equal(freeSwitch({ slots: [goTo(1, 'a'), { kind: 'switch', index: 2, assigned: true }, { kind: 'switch', index: 3, assigned: false }] }), 3);
  assert.equal(freeSwitch({ slots: Array.from({ length: 8 }, (_, i) => goTo(i + 1, 'a')) }), 0, 'none when all eight are taken');
});

test('pages sit in rows of four, every other row shifted half a step', () => {
  const one = pageMapLayout(1);
  assert.deepEqual(one.boxes, [{ x: MAP_MARGIN, y: MAP_MARGIN_Y, ...MAP_BOX }]);
  const six = pageMapLayout(6);
  assert.equal(six.boxes.length, 6);
  assert.deepEqual(six.boxes.slice(0, 4).map((b) => b.y), [MAP_MARGIN_Y, MAP_MARGIN_Y, MAP_MARGIN_Y, MAP_MARGIN_Y]);
  assert.ok(six.boxes[4].x > six.boxes[0].x && six.boxes[4].y > six.boxes[0].y, 'the second row is shifted');
  for (const box of six.boxes) assert.ok(box.x + box.w <= six.width - MAP_MARGIN && box.y + box.h <= six.height - MAP_MARGIN_Y, 'inside the map');
  for (let i = 0; i < six.boxes.length; i += 1)
    for (let j = i + 1; j < six.boxes.length; j += 1) {
      const a = six.boxes[i], b = six.boxes[j];
      assert.ok(a.x + a.w <= b.x || b.x + b.w <= a.x || a.y + a.h <= b.y || b.y + b.h <= a.y, 'no two overlap');
    }
});

test('every arrow\'s label is inside the map, however far along a row it goes', () => {
  for (const count of [3, 4, 6, 8]) {
    const { boxes, width, height } = pageMapLayout(count);
    for (const a of boxes) for (const b of boxes) {
      if (a === b) continue;
      const { labelX, labelY } = curvedArrow(a, b);
      assert.ok(labelX > 10 && labelX < width - 10 && labelY > 10 && labelY < height - 10,
        `${count} pages: the label of an arrow from (${a.x}, ${a.y}) to (${b.x}, ${b.y}) is at (${labelX}, ${labelY}), in ${width} x ${height}`);
    }
  }
});

test('an arrow leaves one box\'s edge and ends just short of the other\'s, there and back apart', () => {
  const a = { x: 0, y: 0, w: 100, h: 50 }, b = { x: 300, y: 0, w: 100, h: 50 };
  assert.deepEqual(boxEdgePoint(a, 200, 25), { x: 100, y: 25 });
  const there = curvedArrow(a, b), back = curvedArrow(b, a);
  const [, sx, sy] = there.path.match(/^M ([\d.-]+) ([\d.-]+)/).map(Number);
  assert.ok(Math.abs(sx - 100) < 0.2 && sy >= 0 && sy <= 50, `starts on a's right edge (${sx}, ${sy})`);
  const end = there.path.split(' ').slice(-2).map(Number);
  assert.ok(end[0] < 300 && end[0] > 296, `stops short of b for the head (${end[0]})`);
  assert.ok(Math.sign(there.labelY - 25) === -Math.sign(back.labelY - 25) && there.labelY !== 25, 'the two bow to opposite sides');
});

test('a switch most pages share is one badge, not an arrow from each', () => {
  const ids = ['a', 'b', 'c', 'd', 'e'];
  const pages = ids.map((pageId) => ({ pageId, slots: pageId === 'e' ? [goTo(2, 'a')] : [goTo(1, 'a'), goTo(3, 'b')] }));
  pages[1].slots.push(goTo(5, 'e'));
  const edges = pageSwitchEdges(pages);
  const { shared, rest } = sharedSwitches(pages, edges);
  assert.deepEqual(shared.map((g) => [g.index, g.to, g.from.join('')]), [[1, 'a', 'abcd'], [3, 'b', 'abcd']],
    'S1 and S3 on four of five pages are shared');
  assert.deepEqual(rest, [{ from: 'b', to: 'e', index: 5 }, { from: 'e', to: 'a', index: 2 }], 'what only one page does stays an arrow');
  const two = [{ pageId: 'x', slots: [goTo(1, 'y')] }, { pageId: 'y', slots: [goTo(1, 'y')] }];
  assert.equal(sharedSwitches(two, pageSwitchEdges(two)).shared.length, 0, 'two pages are never a badge');
});
