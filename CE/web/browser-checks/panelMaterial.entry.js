/**
 * A panel finished in its set's material, on the edit surface or the preview surface, with things
 * moving over it.
 *
 * WebKitGTK without compositing re-ran a lit panel finish (an SVG filter: noise, two lights) for
 * every region a child repainted, so a hammertone panel with four bars sweeping it drew at 2 fps
 * where the same panel unfinished drew at 60. The surfaces now draw the finish once into a bitmap
 * (utils/materialRaster.js); this page is what both engines are measured and compared on:
 * panelMaterial.mjs in Chromium, and by hand in WebKitGTK (the steps are in that file).
 */
import { mount, unmount, flushSync } from 'svelte';
import PanelMaterialHarness from './PanelMaterialHarness.svelte';
import { panels, activePanelId } from '../src/CE_Application/stores/panels.js';
import { setMaterialRasterEnabled } from '../src/CE_Application/utils/materialRaster.js';
import { pictureOfElement, svgOfElement } from '../src/CE_Application/utils/domPicture.js';
import { createControl } from '../src/CE_Application/models/componentTypes.js';

window.__conspire__ = undefined;

let mounted = null;
let movers = [];
let current = null;

function surface() { return document.querySelector('#host .panel-surface'); }
function solidLayer() { return surface()?.querySelector('.bg-layer'); }

/** A section across the panel, 20 px in from its edges: where a real panel's controls sit. */
function section(width, height, colour = null) {
  const group = createControl('Group');
  group._children.Core.id = 'section';
  Object.assign(group._children.Transform, { x: 20, y: 20, width: width - 40, height: height - 40 });
  // An author's colour survives the set; the factory one is replaced by the set's section surface.
  if (colour) group._children.Background._children.Fill.colour = colour;
  return group;
}

/** One of each of `types` in a row across the panel, as a set draws them. */
function row(types, width) {
  return types.map((type, i) => {
    const control = createControl(type);
    control._children.Core.id = `c${i}-${type}`;
    const w = Math.min(160, (width - 80) / types.length - 10);
    Object.assign(control._children.Transform, { x: 40 + i * (w + 10), y: 60, width: w, height: Math.min(w, 120) });
    return control;
  });
}

function panelFor({ setId, width, height, bgColour, group, types, sectionColour }) {
  return {
    id: 'p1', name: 'M', width, height, controlSet: { id: setId }, ...(bgColour ? { bgColour } : {}),
    controls: [...(group ? [section(width, height, sectionColour)] : []), ...(types ? row(types, width) : [])],
  };
}

function addMovers(count, height) {
  movers = [];
  for (let i = 0; i < count; i++) {
    const bar = document.createElement('div');
    bar.style.cssText = `position:absolute;top:${20 + i * (height - 40) / count}px;left:0;width:3px;height:${(height - 60) / count}px;background:#ffd34a;z-index:5;pointer-events:none`;
    surface().appendChild(bar);
    movers.push(bar);
  }
}

window.__panelMaterial = {
  /**
   * Mount one surface with `moving` bars over it (four playheads' worth of motion, each its own
   * lane). `raster: false` asks for the live filter, the way the surfaces drew before.
   */
  show({ setId, mode = 'preview', width = 1200, height = 600, scale = 1, moving = 4, bgColour, raster = true, hidden = false, group = false, types = null, sectionColour = null } = {}) {
    if (mounted) { unmount(mounted); mounted = null; }
    document.getElementById('host').style.display = hidden ? 'none' : '';
    setMaterialRasterEnabled(raster);
    current = { setId, width, height, bgColour, group, types, sectionColour };
    const panel = panelFor(current);
    panels.set([panel]);
    activePanelId.set('p1');
    mounted = mount(PanelMaterialHarness, { target: document.getElementById('host'), props: { initial: { mode, panel, scale } } });
    flushSync();
    addMovers(moving, height);
    return { mode, setId, filters: this.filters() };
  },
  /** Change the mounted surface in place: `{ scale }`, `{ bgColour }`, `{ setId }`. */
  update({ scale, ...look } = {}) {
    const patch = {};
    if (scale != null) patch.scale = scale;
    if (Object.keys(look).length) {
      current = { ...current, ...look };
      patch.panel = panelFor(current);
      panels.set([patch.panel]);
    }
    mounted.update(patch);
    flushSync();
    return this.layer();
  },
  /** The surfaces lit by light maps, and the material filters still live on the surface. */
  lights() {
    const live = [...surface().querySelectorAll('*')].filter((el) => /url\("?#(surface|part)-material-/.test(getComputedStyle(el).filter));
    const owner = (el) => el.closest('[data-control-id]')?.getAttribute('data-control-id') ?? '?';
    return {
      overlaid: surface().querySelectorAll('[data-material-light]').length,
      liveMaterials: live.length,
      liveOn: live.map((el) => `${owner(el)}:${el.getAttribute('data-effect-surface') ?? el.className?.baseVal ?? el.className}`),
    };
  },
  /** Resolves once at least `count` backgrounds are lit by maps and no material filter is live, or after `ms`. */
  async lightsReady(ms = 20000, count = 1) {
    const started = performance.now();
    while (performance.now() - started < ms) {
      const now = this.lights();
      if (now.overlaid >= count && now.liveMaterials === 0) {
        await new Promise((r) => requestAnimationFrame(() => requestAnimationFrame(r)));
        return { ready: true, ms: Math.round(performance.now() - started), ...now };
      }
      await new Promise((r) => setTimeout(r, 25));
    }
    return { ready: false, ms, ...this.lights() };
  },
  /** Every element on the surface drawn through an SVG filter right now, by what it is. */
  filters() {
    return [...surface().querySelectorAll('*')]
      .filter((el) => /url\(/.test(getComputedStyle(el).filter))
      .map((el) => `${el.className?.baseVal ?? el.className}`.split(' ')[0] + ` ${el.offsetWidth ?? el.getBoundingClientRect().width | 0}×${el.offsetHeight ?? el.getBoundingClientRect().height | 0}`);
  },
  /** What the solid layer is drawn with right now. */
  layer() {
    const el = solidLayer();
    if (!el) return null;
    const style = getComputedStyle(el);
    return {
      filter: style.filter,
      image: style.backgroundImage.slice(0, 60),
      raster: el.hasAttribute('data-material-raster'),
      background: style.backgroundColor,
      pictureStyle: el.getAttribute('data-picture-style'),
    };
  },
  /** Resolves once the solid layer is drawn from a bitmap other than `previous`, or after `ms`. */
  async rasterReady(ms = 20000, previous = null) {
    const started = performance.now();
    while (performance.now() - started < ms) {
      const el = solidLayer();
      const image = el ? getComputedStyle(el).backgroundImage : '';
      if (el?.hasAttribute('data-material-raster') && image.startsWith('url(') && image !== previous) {
        await new Promise((r) => requestAnimationFrame(() => requestAnimationFrame(r)));
        return { ready: true, ms: Math.round(performance.now() - started), image };
      }
      await new Promise((r) => setTimeout(r, 25));
    }
    return { ready: false, ms };
  },
  /** The natural size of the bitmap the layer paints (its density), or null. */
  async rasterSize() {
    const match = /url\("?([^")]+)"?\)/.exec(getComputedStyle(solidLayer()).backgroundImage);
    if (!match) return null;
    const image = new Image();
    image.src = match[1];
    await image.decode();
    return { width: image.naturalWidth, height: image.naturalHeight };
  },
  /** requestAnimationFrame callbacks in `ms`, with every mover stepped on each one. */
  async frames(ms = 3000) {
    const width = surface().offsetWidth;
    let count = 0;
    const started = performance.now();
    await new Promise((resolve) => {
      function step(now) {
        count++;
        const t = (now - started) / 1000;
        movers.forEach((bar, i) => { bar.style.transform = `translateX(${((t * (180 + 40 * i)) % (width - 3)).toFixed(1)}px)`; });
        if (now - started < ms) requestAnimationFrame(step); else resolve();
      }
      requestAnimationFrame(step);
    });
    return { count, ms: Math.round(performance.now() - started), fps: Math.round(count / ((performance.now() - started) / 1000)) };
  },
  /** Show a surface mounted with `hidden: true`. */
  reveal() { document.getElementById('host').style.display = ''; },
  hideMovers() { movers.forEach((bar) => { bar.style.display = 'none'; }); },
  /** The panel's box on the page (the surface's own, border and all, with `whole`), for a screenshot. */
  box(whole = false) {
    const r = (whole ? surface() : solidLayer()).getBoundingClientRect();
    return { x: r.left, y: r.top, width: r.width, height: r.height };
  },
  /** File → Export Picture's two steps on this surface: the SVG it builds, and the picture. */
  async picture(scale = 1) {
    this.hideMovers();
    const svg = await svgOfElement(surface(), { scale });
    const picture = await pictureOfElement(surface(), { scale });
    return {
      usesFilter: /filter:\s*url\(#panel-material-/.test(svg.svg) && /<filter\b/.test(svg.svg),
      sectionFilter: /filter:\s*url\(#surface-material-/.test(svg.svg),
      carriesLight: /class="material-light/.test(svg.svg),
      carriesBitmap: svg.svg.includes('blob:') || svg.svg.includes('data:image/png'),
      unresolved: svg.unresolved,
      url: picture.canvas.toDataURL('image/png'),
    };
  },
  /**
   * Two images of the same size, pixel by pixel: the largest difference in any channel, the mean,
   * the share of pixels more than `far` levels apart in some channel, and where the first few are.
   */
  async compare(a, b, far = 8) {
    const load = (src) => new Promise((resolve, reject) => { const i = new Image(); i.onload = () => resolve(i); i.onerror = reject; i.src = src; });
    const [ia, ib] = await Promise.all([load(a), load(b)]);
    if (ia.naturalWidth !== ib.naturalWidth || ia.naturalHeight !== ib.naturalHeight) {
      return { sizeMismatch: `${ia.naturalWidth}×${ia.naturalHeight} against ${ib.naturalWidth}×${ib.naturalHeight}` };
    }
    const pixels = (img) => {
      const c = document.createElement('canvas'); c.width = img.naturalWidth; c.height = img.naturalHeight;
      const x = c.getContext('2d'); x.drawImage(img, 0, 0); return x.getImageData(0, 0, c.width, c.height).data;
    };
    const pa = pixels(ia); const pb = pixels(ib);
    let max = 0; let sum = 0; let farCount = 0; const where = [];
    for (let i = 0; i < pa.length; i += 4) {
      let worst = 0;
      for (let k = 0; k < 3; k++) { const d = Math.abs(pa[i + k] - pb[i + k]); sum += d; if (d > worst) worst = d; }
      if (worst > max) max = worst;
      if (worst > far) { farCount++; if (where.length < 6) where.push(`${(i / 4) % ia.naturalWidth},${Math.floor(i / 4 / ia.naturalWidth)}`); }
    }
    const n = pa.length / 4;
    return { max, mean: sum / (n * 3), far: farCount / n, where };
  },
};
