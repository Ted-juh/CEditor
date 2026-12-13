// The ribbon drawn by its style against the same ribbon drawn with its own parts
// (models/ribbonFormParts.js), both by the real renderer, rasterised and compared pixel by pixel.
import { mount, flushSync } from 'svelte';
import RibbonRenderer from '../src/CE_Application/editor/RibbonRenderer.svelte';
import { createControl } from '../src/CE_Application/models/componentTypes.js';
import { ribbonAsPartsPatch } from '../src/CE_Application/models/ribbonFormParts.js';
import { setNestedValue } from '../src/CE_Application/stores/controlTreeUtils.js';

const host = document.getElementById('host');

function control(spec) {
  const c = createControl(spec.type ?? 'Ribbon');
  Object.assign(c._children.Ribbon, spec.x);
  c._children.Core.id = `r${Math.random().toString(36).slice(2, 8)}`;
  return c;
}
function asParts(c) {
  const next = structuredClone(c);
  for (const [path, value] of Object.entries(ribbonAsPartsPatch(c))) setNestedValue(next, path, structuredClone(value));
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
  mount(RibbonRenderer, { target: a, props: { control: plain, width: spec.w, height: spec.h } });
  mount(RibbonRenderer, { target: b, props: { control: asParts(plain), width: spec.w, height: spec.h } });
  flushSync();
  const pa = await raster(a.querySelector('svg'), spec.w, spec.h);
  const pb = await raster(b.querySelector('svg'), spec.w, spec.h);
  let differ = 0;
  for (let i = 0; i < pa.length; i += 4) {
    if (Math.max(Math.abs(pa[i] - pb[i]), Math.abs(pa[i + 1] - pb[i + 1]), Math.abs(pa[i + 2] - pb[i + 2])) > 24) differ += 1;
  }
  return { differ, total: spec.w * spec.h, partsOn: !!b.querySelector('[data-part]') };
};
window.ready = true;
