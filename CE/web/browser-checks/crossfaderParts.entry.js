// The crossfader drawn by its handle style against the same crossfader drawn with its own parts
// (models/crossfaderFormParts.js), both by the real renderer, rasterised and compared pixel by pixel.
import { mount, flushSync } from 'svelte';
import CrossfaderRenderer from '../src/CE_Application/editor/CrossfaderRenderer.svelte';
import { createControl } from '../src/CE_Application/models/componentTypes.js';
import { crossfaderAsPartsPatch } from '../src/CE_Application/models/crossfaderFormParts.js';
import { setNestedValue } from '../src/CE_Application/stores/controlTreeUtils.js';

const host = document.getElementById('host');

function control(spec) {
  const c = createControl('Crossfader');
  Object.assign(c._children.Crossfader, spec.x);
  c._children.Core.id = `c${Math.random().toString(36).slice(2, 8)}`;
  return c;
}
function asParts(c) {
  const next = structuredClone(c);
  for (const [path, value] of Object.entries(crossfaderAsPartsPatch(c))) setNestedValue(next, path, structuredClone(value));
  return next;
}
async function raster(svg, w, h) {
  const xml = new XMLSerializer().serializeToString(svg);
  const img = new Image();
  img.src = `data:image/svg+xml;charset=utf-8,${encodeURIComponent(xml)}`;
  await img.decode();
  const canvas = document.createElement('canvas');
  canvas.width = w; canvas.height = h;
  const g = canvas.getContext('2d');
  g.fillStyle = '#121212'; g.fillRect(0, 0, w, h);
  g.drawImage(img, 0, 0);
  return g.getImageData(0, 0, w, h).data;
}
window.compare = async (spec) => {
  host.innerHTML = '';
  const a = document.createElement('div'); const b = document.createElement('div');
  for (const d of [a, b]) { d.style.cssText = `position:relative;width:${spec.w}px;height:${spec.h}px`; host.append(d); }
  const plain = control(spec);
  const ca = mount(CrossfaderRenderer, { target: a, props: { control: plain, width: spec.w, height: spec.h } });
  const cb = mount(CrossfaderRenderer, { target: b, props: { control: asParts(plain), width: spec.w, height: spec.h } });
  flushSync();
  const pa = await raster(a.querySelector('svg'), spec.w, spec.h);
  const pb = await raster(b.querySelector('svg'), spec.w, spec.h);
  // A pixel differs when its colour is more than 56 levels from the other drawing's there and from all
  // eight around it there, both ways. A handle style draws a circle as a <circle> and a part as a path
  // of two arcs, and Chromium 158 rasterises the two edges up to 52 levels apart on the pixels the edge
  // crosses, where builds before it agreed: the same shape, antialiased differently. Next to such a
  // pixel the other drawing has the same colour; where a shape is moved, resized or missing it has not.
  const near = (from, to, i) => {
    const x = (i / 4) % spec.w, y = Math.floor(i / 4 / spec.w);
    for (let dy = -1; dy <= 1; dy += 1) {
      for (let dx = -1; dx <= 1; dx += 1) {
        const nx = x + dx, ny = y + dy;
        if (nx < 0 || ny < 0 || nx >= spec.w || ny >= spec.h) continue;
        const j = (ny * spec.w + nx) * 4;
        if (Math.max(Math.abs(from[i] - to[j]), Math.abs(from[i + 1] - to[j + 1]), Math.abs(from[i + 2] - to[j + 2])) <= 56) return true;
      }
    }
    return false;
  };
  let differ = 0;
  for (let i = 0; i < pa.length; i += 4) {
    if (!near(pa, pb, i) || !near(pb, pa, i)) differ += 1;
  }
  return { differ, total: spec.w * spec.h, partsOn: !!b.querySelector('[data-part]') };
};
window.ready = true;
