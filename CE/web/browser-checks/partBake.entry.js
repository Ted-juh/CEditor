/**
 * The static-part bake, proved in pixels.
 *
 * utils/partsToSvg.js compiles a component's unchanging parts to one SVG, and the whole argument for
 * doing it is that the picture is the one the live renderer paints. Its unit tests pin the markup;
 * nothing pinned that the markup LOOKS like the live part, and three things it had long drawn did
 * not: a gradient at any angle but 0, 90, 180 or 270 ran along a different line, a faded part's
 * border let its fill through, and stops stored out of order were drawn in that order
 * (partBake.mjs has what each measured).
 *
 * Each case here is one part, or a few, drawn twice by the editor's own renderer (PanelShotHarness →
 * CanvasControl): once in a component of its own, which has too few parts to bake and so is drawn
 * live, and once in a component that also holds three parts that paint nothing, which is enough for
 * staticPartBaking to fold them. browser-checks/partBake.mjs compares the two panels.
 */
import { mount } from 'svelte';
import PanelShotHarness from './PanelShotHarness.svelte';
import { createControl } from '../src/CE_Application/models/componentTypes.js';
import { SECTION_DEFAULTS } from '../src/CE_Application/models/sectionDefaults.js';
import { createPartNode } from '../src/CE_Application/utils/customComponentFactory.js';
import { BAKED_PART_NAME, bakeDiagnostics } from '../src/CE_Application/utils/staticPartBaking.js';

const clone = (value) => JSON.parse(JSON.stringify(value));
const CELL = 72;
const COLUMNS = 8;

/** A part: `fill` and `border` are patches on the Background's Fill and Border; no border unless given. */
function part(name, kind, layout, { fill = {}, border = null, corners = {}, meta = null, opacity = 1, zIndex = 0 } = {}) {
  const node = createPartNode(name, {
    kind, opacity, zIndex,
    layout: { xUnit: 'px', yUnit: 'px', widthUnit: 'px', heightUnit: 'px', anchorX: 'left', anchorY: 'top', ...layout },
    sections: { Background: clone(SECTION_DEFAULTS.Background) },
    ...(meta ? { meta } : {}),
  });
  const background = node._children.Background._children;
  Object.assign(background.Fill, { colour: 'FF3E8FD0', ...fill });
  Object.assign(background.Border, border
    ? { enabled: true, linked: true, style: 'solid', thickness: 2, colour: 'FFF2E3A0', ...border }
    : { enabled: false });
  Object.assign(background.Corners, { linked: true, radius: 0, ...corners });
  return node;
}

const linear = (angle, stops = [['F0C040', 0], ['C0392B', 55], ['1B2B35', 100]]) =>
  ({ gradientEnabled: true, gradient: { type: 'linear', angle, stops: stops.map(([color, position]) => ({ color, position })) } });
const radial = (centerX, centerY, radiusX, radiusY) =>
  ({ gradientEnabled: true, gradient: { type: 'radial', centerX, centerY, radiusX, radiusY, stops: [{ color: 'FFFFFF', position: 0 }, { color: '2E86C1', position: 60 }, { color: '0B141A', position: 100 }] } });

const HOLED = 'M 0 0.5 C 0 0.2 0.2 0 0.5 0 C 0.8 0 1 0.2 1 0.5 C 1 0.8 0.8 1 0.5 1 C 0.2 1 0 0.8 0 0.5 Z M 0.3 0.3 L 0.7 0.3 L 0.7 0.7 L 0.3 0.7 Z';
const BLOB = 'M 0.1 0 L 0.9 0 A 0.1 0.2 0 0 1 1 0.2 L 1 1 L 0.5 0.6 L 0 1 L 0 0.2 A 0.1 0.2 0 0 1 0.1 0 Z';
const WAVE = 'M 0 0.5 C 0.25 0 0.25 1 0.5 0.5 C 0.75 0 0.75 1 1 0.5';

// [name, parts]. At most three parts a case: a fourth would bake the "live" copy too.
const CASES = [
  ['box', [part('a', 'rectangle', { x: 6, y: 6, width: 50, height: 30 })]],
  ['box rounded, bordered, faded', [part('a', 'rectangle', { x: 6, y: 6, width: 50, height: 40 }, { corners: { radius: 9 }, border: { thickness: 4 }, opacity: 0.5 })]],
  ['box translucent colours', [part('a', 'rectangle', { x: 6, y: 6, width: 50, height: 40 }, { fill: { colour: '803E8FD0' }, border: { thickness: 3, colour: '80F2E3A0' } })]],
  ['box turned about a far pivot', [part('a', 'rectangle', { x: 28, y: 6, width: 6, height: 18, rotation: -135, pivotX: 50, pivotY: 160 }, { border: { thickness: 1 } })]],
  ['gradient 45 on a wide box', [part('a', 'rectangle', { x: 4, y: 20, width: 56, height: 18 }, { fill: linear(45) })]],
  ['gradient 120 on a tall box', [part('a', 'rectangle', { x: 20, y: 4, width: 22, height: 56 }, { fill: linear(120), corners: { radius: 6 } })]],
  ['gradient 300, turned', [part('a', 'rectangle', { x: 10, y: 14, width: 44, height: 30, rotation: 25 }, { fill: linear(300) })]],
  ['gradient 180 over a solid', [part('a', 'rectangle', { x: 6, y: 6, width: 50, height: 44 }, { fill: linear(180), corners: { radius: 12 }, border: {} })]],
  ['radial, an ellipse off centre', [part('a', 'rectangle', { x: 4, y: 12, width: 56, height: 36 }, { fill: radial(30, 40, 35, 70) })]],
  ['radial, unsorted stops', [part('a', 'rectangle', { x: 6, y: 6, width: 48, height: 48 }, { fill: { gradientEnabled: true, gradient: { type: 'radial', centerX: 50, centerY: 50, radiusX: 50, radiusY: 50, stops: [{ color: '0B141A', position: 100 }, { color: 'FFFFFF', position: 0 }, { color: 'E67E22', position: 40 }] } } })]],
  ['circle', [part('a', 'circle', { x: 8, y: 8, width: 44, height: 44 }, { border: { thickness: 3 } })]],
  ['ring', [part('a', 'ring', { x: 8, y: 8, width: 44, height: 44 }, { fill: { solidEnabled: false }, border: { thickness: 5, colour: 'FF9FC8E4' } })]],
  ['capsule, gradient inside its border', [part('a', 'capsule', { x: 4, y: 18, width: 56, height: 24 }, { fill: linear(60), border: { thickness: 3 } })]],
  ['circle on a box that is not square', [part('a', 'circle', { x: 14, y: 4, width: 30, height: 54 }, { fill: radial(50, 30, 50, 50) })]],
  ['star, bordered', [part('a', 'star', { x: 6, y: 6, width: 50, height: 50 }, { border: { thickness: 2 } })]],
  ['diamond, gradient, bordered', [part('a', 'diamond', { x: 6, y: 6, width: 52, height: 40 }, { fill: linear(135), border: { thickness: 3 } })]],
  ['parallelogram, turned, faded', [part('a', 'parallelogram', { x: 8, y: 18, width: 46, height: 22, rotation: 20 }, { opacity: 0.6 })]],
  ['hexagon outline only', [part('a', 'hexagon', { x: 6, y: 10, width: 50, height: 42 }, { fill: { solidEnabled: false }, border: { thickness: 2 } })]],
  ['arrow and chevron and plus', [
    part('a', 'arrow', { x: 2, y: 2, width: 30, height: 20 }),
    part('b', 'chevron', { x: 34, y: 4, width: 26, height: 22 }, { fill: { colour: 'FFE67E22' }, zIndex: 1 }),
    part('c', 'plus', { x: 18, y: 28, width: 28, height: 28 }, { fill: { colour: 'FF58D68D' }, border: { thickness: 1 }, zIndex: 2 }),
  ]],
  ['line, its fill\'s colour', [part('a', 'line', { x: 6, y: 26, width: 50, height: 8 })]],
  ['line, bordered and turned', [part('a', 'line', { x: 6, y: 26, width: 50, height: 8, rotation: -30 }, { border: { thickness: 4, colour: 'FFE74C3C' } })]],
  ['pen, closed', [part('a', 'path', { x: 6, y: 6, width: 50, height: 46 }, { meta: { vectorPoints: [[0, 0.2], [0.6, 0], [1, 0.7], [0.4, 1], [0.1, 0.6]], closed: true }, border: { thickness: 2 } })]],
  ['pen, open', [part('a', 'path', { x: 6, y: 6, width: 50, height: 46 }, { meta: { vectorPoints: [[0, 1], [0.3, 0], [0.6, 1], [1, 0.2]], closed: false }, border: { thickness: 3, colour: 'FF58D68D' } })]],
  ['compound path with a hole', [part('a', 'path', { x: 6, y: 6, width: 50, height: 50 }, { meta: { pathData: HOLED, closed: true } })]],
  ['compound path, arcs, gradient', [part('a', 'path', { x: 4, y: 8, width: 56, height: 40 }, { meta: { pathData: BLOB, closed: true }, fill: linear(200) })]],
  ['compound path, turned, faded, over a box', [
    part('a', 'rectangle', { x: 4, y: 4, width: 56, height: 56 }, { fill: { colour: 'FF22313A' } }),
    part('b', 'path', { x: 10, y: 12, width: 44, height: 36, rotation: 15 }, { meta: { pathData: BLOB, closed: true }, fill: radial(50, 50, 60, 60), opacity: 0.8, zIndex: 1 }),
  ]],
  ['open compound path', [part('a', 'path', { x: 4, y: 14, width: 56, height: 30 }, { meta: { pathData: WAVE, closed: false }, border: { thickness: 3, colour: 'FFF0C040' } })]],
  ['open compound path, no border', [part('a', 'path', { x: 4, y: 14, width: 56, height: 30 }, { meta: { pathData: WAVE, closed: false } })]],
];

/** Three parts that paint nothing: enough, with a case's own, for the bake to fold them. */
const padding = () => ['pad1', 'pad2', 'pad3'].map((name) =>
  part(name, 'rectangle', { x: 0, y: 0, width: 4, height: 4 }, { fill: { solidEnabled: false } }));

function panelOf(padded) {
  const controls = CASES.map(([, parts], index) => {
    const control = createControl('CustomComponent', {
      Core: { id: `case${index}`, name: `case${index}` },
      Transform: { x: 4 + (index % COLUMNS) * CELL, y: 4 + Math.floor(index / COLUMNS) * CELL, width: 64, height: 64 },
    });
    const all = [...clone(parts), ...(padded ? padding() : [])];
    control._children.Parts = { _type: 'Parts', _children: Object.fromEntries(all.map((node) => [node.name, node])) };
    return control;
  });
  return { id: padded ? 'baked' : 'live', name: 'bake', width: 8 + COLUMNS * CELL, height: 8 + Math.ceil(CASES.length / COLUMNS) * CELL, bgColour: 'FF1E1E1E', controls, scripts: [] };
}

const live = panelOf(false);
const baked = panelOf(true);
mount(PanelShotHarness, { target: document.getElementById('live'), props: { panel: live } });
mount(PanelShotHarness, { target: document.getElementById('baked'), props: { panel: baked } });

window.__partBake = {
  cases: CASES.map(([name], index) => ({ name, x: 4 + (index % COLUMNS) * CELL, y: 4 + Math.floor(index / COLUMNS) * CELL, size: 64 })),
  bakedName: BAKED_PART_NAME,
  // Why a part of the padded panel is still live, if any is: every case here is meant to bake whole.
  refusals: baked.controls.flatMap((control, index) => bakeDiagnostics(control).refusals.map((r) => `${CASES[index][0]}: ${r.part}: ${r.why}`)),
};
