/**
 * materialRaster.js — a lit finish, drawn once into bitmaps.
 *
 * WHY. A material is an SVG filter (utils/materialFilter.js): noise, read as a height map, lit by a
 * lamp. Left live, the engine runs it again for every region it repaints, and anything that moves
 * (a meter, a playhead, a knob being turned) repaints a region every frame. WebKitGTK without
 * compositing re-runs the whole chain for each of those regions, and that is how the app runs off
 * Windows for everyone, not only under software rendering: JUCE's Linux webview sets WebKit's
 * hardware acceleration policy to "never" (juce_WebBrowserComponent_linux.cpp). Measured on
 * 2026-11-29, four bars sweeping a 1200×600 Laboratory panel (hammer, strength 80) drew 6 frames in
 * 3 s, the same panel on Gemstone (no finish) 185; with one Laboratory section on it, 6 again once
 * the panel was fixed. The finish never changes while things move over it, so it is drawn once.
 *
 * TWO WAYS, for two kinds of surface.
 *
 *   - The panel's solid layer is one colour (PanelSolidLayer.svelte). The page's own `<filter>`
 *     element (copied, not rewritten, so the bitmap cannot disagree with the filter it stands for)
 *     is applied to a rectangle of that colour in an SVG image, drawn onto a canvas at the
 *     resolution the panel is on screen, and kept as a PNG behind a `blob:` URL: the finished
 *     picture, painted as the layer's background-image.
 *   - A control's or a section's background is fills and a border, any of which may change or
 *     animate (EffectSurfaceActive.svelte). What is drawn once there is the LIGHT, not the result:
 *     the same filter cut down to its noise and one lamp (materialMapSpecs), a diffuse map and a
 *     specular map, laid over the live background with `mix-blend-mode: multiply` and
 *     `plus-lighter` and clipped to its shape. For an opaque background that is the filter's own
 *     arithmetic (lit = diffuse × colour + specular, within the shape), so only such backgrounds
 *     take it; any other keeps the live filter.
 *
 * WHAT IT IS NOT. Not a second renderer: the browser's own filter makes the pixels, once. And not
 * a picture: File → Export Picture draws at up to 4×, and a bitmap made for the screen would come
 * out enlarged. So the surfaces carry `data-picture-style` (the live filter) and the light overlays
 * `data-picture-skip` (utils/domPicture.js), and the picture's copy draws the filter instead.
 *
 * Anything that fails (an engine that will not draw the image, a canvas it will not read back)
 * leaves the surface on the live filter: slower where it was slow, never wrong.
 *
 * WHAT IT LOOKS LIKE. In Chromium (WebView2) the result is the live filter's picture to the pixel,
 * at every zoom and density tried (browser-checks/panelMaterial.mjs), but for antialiased corner
 * pixels. In WebKitGTK it agrees with Chromium (within 9 levels, every kind) and is not the same as
 * WebKit's old live filter, for one reason: as a CSS filter on an HTML element, WebKit measures the
 * filter's noise from an ancestor's origin rather than the element's own box. The panel's solid
 * layer sits 1 px inside the surface's border, and the old picture was Chromium's shifted by that
 * pixel (shift it back and they agree within a mean of 1.3 to 1.7 levels, 2026-11-29, WebKitGTK
 * 2.52.6); a section 20 px in had its noise 20 px off. The texture looked the same; it lay
 * differently. Drawn in an SVG image, the noise starts at the surface, where Chromium and the
 * Filter Effects spec put it, so off Windows a finish now lies as it does on Windows.
 */

const SVG_NS = 'http://www.w3.org/2000/svg';

/**
 * The most pixels one raster may have. Chromium and WebKit both cap a filter's own working area at
 * 4096 × 4096 and lower its resolution beyond it (FilterEffect's maxFilterArea), so a live filter on
 * a panel larger than that on screen was never at full resolution either.
 */
export const MAX_RASTER_PIXELS = 4096 * 4096;

/**
 * How many rasters nobody shows are kept, for the surface that comes back (edit ⇄ preview). A
 * panel's controls share theirs by size, so this is a handful, not one per control.
 */
export const RETAINED_RASTERS = 24;

/**
 * Svelte context under which a panel surface hands what lies beneath it its zoom, as a getter: a
 * change asks for rasters at the new density (PanelSurface, PanelPreviewSurface; read by
 * EffectSurfaceActive).
 */
export const SURFACE_SCALE_CONTEXT_KEY = 'ce.surfaceScale';

/**
 * Device pixels per panel pixel for a raster of a `width` × `height` panel shown at `onScreen`
 * (CSS pixels per panel pixel, transforms included) on a display of `devicePixelRatio`, rounded so
 * that a zoom's small steps share a raster, and lowered until it fits MAX_RASTER_PIXELS.
 */
export function rasterResolution(width, height, onScreen = 1, devicePixelRatio = 1, maxPixels = MAX_RASTER_PIXELS) {
  const w = Math.max(1, Number(width) || 1);
  const h = Math.max(1, Number(height) || 1);
  const wanted = Math.max(0.05, (Number(onScreen) || 1) * (Number(devicePixelRatio) || 1));
  const fit = Math.sqrt(maxPixels / (w * h));
  return Math.max(0.05, Math.round(Math.min(wanted, fit) * 100) / 100);
}

/** The raster's size in pixels: never zero, never more than the resolution asks for. */
export function rasterPixels(width, height, resolution) {
  return {
    pixelWidth: Math.max(1, Math.round(width * resolution)),
    pixelHeight: Math.max(1, Math.round(height * resolution)),
  };
}

/**
 * The SVG image the raster is drawn from: `filterMarkup` (a serialised `<filter>` whose id is
 * `filterId`) on a `width` × `height` rectangle of `fill`, `resolution` device pixels per panel
 * pixel. The viewBox keeps the filter in panel units, so its noise is the same noise the live filter
 * draws at the same place; only the number of pixels it is sampled at changes.
 *
 * Or, given a `body`, that markup in place of the rectangle (it applies the filter itself), over a
 * region whose top left is `origin`: shadows cast from a silhouette (shadowCastSpecs), which reach
 * past the box they are cast from.
 */
export function materialRasterSvg({ filterMarkup, filterId, width, height, fill, resolution = 1, origin = null, body = null }) {
  const { pixelWidth, pixelHeight } = rasterPixels(width, height, resolution);
  const [ox, oy] = origin ?? [0, 0];
  return `<svg xmlns="${SVG_NS}" width="${pixelWidth}" height="${pixelHeight}" viewBox="${ox} ${oy} ${width} ${height}" preserveAspectRatio="none">`
    + `<defs>${filterMarkup}</defs>`
    + (body ?? `<rect x="${ox}" y="${oy}" width="${width}" height="${height}" fill="${fill}" filter="url(#${filterId})"/>`)
    + '</svg>';
}

/** Everything a raster depends on, as one string: equal keys draw identical pixels. */
export function materialRasterKey({ filterMarkup, width, height, fill, resolution, origin = null, body = null }) {
  return JSON.stringify([filterMarkup, width, height, fill, resolution, ...(origin || body ? [origin, body] : [])]);
}

// --- Drawing it -------------------------------------------------------------------------------------

/**
 * The spec for the raster behind `layer`, a surface's solid layer, lit by the filter `filterId`:
 * the layer's own colour and size, the filter as the page has it, and the resolution the layer is
 * on screen at. Null when there is nothing to draw (no filter on the page, a layer with no box).
 */
export function materialRasterSpec(layer, filterId) {
  const filter = layer?.ownerDocument?.getElementById(filterId);
  if (!layer || !filter) return null;
  const width = layer.offsetWidth;
  const height = layer.offsetHeight;
  if (!width || !height) return null;
  const fill = getComputedStyle(layer).backgroundColor;
  if (!fill) return null;
  // One id for every copy, so the same filter on two surfaces is one raster.
  const copy = filter.cloneNode(true);
  copy.setAttribute('id', 'material');
  const filterMarkup = new XMLSerializer().serializeToString(copy);
  return { filterMarkup, filterId: 'material', width, height, fill, resolution: onScreenResolution(layer) };
}

/** Device pixels per CSS pixel `element` is drawn at: its zoom, transforms included, times the display. */
function onScreenResolution(element) {
  const onScreen = element.getBoundingClientRect().width / (element.offsetWidth || 1);
  return rasterResolution(element.offsetWidth, element.offsetHeight, onScreen, globalThis.devicePixelRatio || 1);
}

/**
 * The material filter `filter` cut down to one light: its noise, the blur on it, and the
 * `feDiffuseLighting` or `feSpecularLighting` that `keep` names, which is then the filter's result.
 * The composites that put the light onto the surface are dropped; the overlays do that. Null when
 * the filter has no such light (a matte finish has no specular).
 */
export function oneLightFilter(filter, keep) {
  const copy = filter.cloneNode(true);
  copy.setAttribute('id', 'material');
  const primitives = [...copy.children];
  if (!primitives.some((p) => p.localName === keep)) return null;
  for (const primitive of primitives) {
    if (primitive.localName !== keep && primitive.localName !== 'feTurbulence' && primitive.localName !== 'feGaussianBlur') primitive.remove();
  }
  return new XMLSerializer().serializeToString(copy);
}

/**
 * The specs for the light maps over `surface`, lit by the filter `filterId`: the diffuse light and,
 * if the finish shines, the specular, each on a white rectangle of the surface's size at the
 * resolution it is on screen. Null when there is nothing to draw.
 */
export function materialMapSpecs(surface, filterId) {
  const filter = surface?.ownerDocument?.getElementById(filterId);
  if (!surface || !filter) return null;
  const width = surface.offsetWidth;
  const height = surface.offsetHeight;
  if (!width || !height) return null;
  const resolution = onScreenResolution(surface);
  return ['feDiffuseLighting', 'feSpecularLighting']
    .map((light) => oneLightFilter(filter, light))
    .filter(Boolean)
    .map((filterMarkup) => ({ filterMarkup, filterId: 'material', width, height, fill: '#ffffff', resolution }));
}

/**
 * The specs for shadows cast from a still silhouette over `surface` (utils/shadowCast.js,
 * components/ShadowCast.svelte): per layer, the page's paints-only shadow filter `filterId`,
 * applied to the silhouette `markup` (which names the filter `cast`), over the surface's box and
 * the `reach` its shadows have past it, at the resolution the surface is on screen. In the image the
 * filter's region is given in user space: it is an SVG image's own element, not HTML, which is
 * where WebKit misplaces one (ShadowFilter.svelte). Null when there is nothing to draw.
 */
export function shadowCastSpecs(surface, layers) {
  if (!surface || !layers?.length) return null;
  const width = surface.offsetWidth;
  const height = surface.offsetHeight;
  if (!width || !height) return null;
  const onScreen = surface.getBoundingClientRect().width / width;
  const specs = [];
  for (const { filterId, reach, markup } of layers) {
    const filter = surface.ownerDocument?.getElementById(filterId);
    if (!filter) return null;
    const copy = filter.cloneNode(true);
    copy.setAttribute('id', 'cast');
    copy.setAttribute('filterUnits', 'userSpaceOnUse');
    copy.setAttribute('x', String(-reach));
    copy.setAttribute('y', String(-reach));
    copy.setAttribute('width', String(width + 2 * reach));
    copy.setAttribute('height', String(height + 2 * reach));
    const w = width + 2 * reach;
    const h = height + 2 * reach;
    specs.push({
      filterMarkup: new XMLSerializer().serializeToString(copy), filterId: 'cast', width: w, height: h, fill: '',
      origin: [-reach, -reach], body: markup, resolution: rasterResolution(w, h, onScreen, globalThis.devicePixelRatio || 1),
    });
  }
  return specs;
}

function loadSvgImage(svg) {
  return new Promise((resolve, reject) => {
    const image = new Image();
    image.onload = () => resolve(image);
    image.onerror = () => reject(new Error('the material image did not load'));
    image.src = `data:image/svg+xml;charset=utf-8,${encodeURIComponent(svg)}`;
  });
}

/** One raster, drawn: resolves to a `blob:` URL of a PNG, or null when the engine would not. */
async function drawMaterialRaster(spec) {
  const image = await loadSvgImage(materialRasterSvg(spec));
  const { pixelWidth, pixelHeight } = rasterPixels(spec.width, spec.height, spec.resolution);
  const canvas = document.createElement('canvas');
  canvas.width = pixelWidth;
  canvas.height = pixelHeight;
  const context = canvas.getContext('2d');
  if (!context) return null;
  context.drawImage(image, 0, 0, pixelWidth, pixelHeight);
  const blob = await new Promise((resolve) => {
    try { canvas.toBlob(resolve, 'image/png'); } catch { resolve(null); }
  });
  canvas.width = 0;
  canvas.height = 0;
  return blob ? URL.createObjectURL(blob) : null;
}

// --- Sharing it -------------------------------------------------------------------------------------

// key → { promise, url, users }. Shared, so the edit surface and the preview surface (and the
// Player's) draw one raster between them; counted, so a URL is revoked only once nothing shows it.
const rasters = new Map();
const unused = [];

let rasteriseEnabled = true;
/** Whether surfaces rasterise at all. Off draws the live filter, as before (for comparisons). */
export function setMaterialRasterEnabled(enabled) { rasteriseEnabled = enabled !== false; }
export function materialRasterEnabled() { return rasteriseEnabled; }

/**
 * A raster for `spec`, drawn or shared: `{ key, promise }`, the promise resolving to its URL or null.
 * Every acquire is matched by one releaseMaterialRaster(key).
 */
export function acquireMaterialRaster(spec, draw = drawMaterialRaster) {
  const key = materialRasterKey(spec);
  let entry = rasters.get(key);
  if (!entry) {
    entry = { users: 0, url: null, promise: null };
    entry.promise = Promise.resolve()
      .then(() => draw(spec))
      .catch(() => null)
      .then((url) => {
        entry.url = url;
        // Let go of before it was drawn (and perhaps asked for again since, as a new entry):
        // nothing will show this one.
        if (url && entry.users === 0 && rasters.get(key) !== entry) URL.revokeObjectURL(url);
        return url;
      });
    rasters.set(key, entry);
  }
  const waiting = unused.indexOf(key);
  if (waiting >= 0) unused.splice(waiting, 1);
  entry.users += 1;
  return { key, promise: entry.promise };
}

/** One user fewer. A raster no surface shows is kept a while (RETAINED_RASTERS), then revoked. */
export function releaseMaterialRaster(key) {
  const entry = rasters.get(key);
  if (!entry) return;
  entry.users = Math.max(0, entry.users - 1);
  if (entry.users > 0) return;
  unused.push(key);
  while (unused.length > RETAINED_RASTERS) {
    const old = unused.shift();
    const gone = rasters.get(old);
    rasters.delete(old);
    if (gone?.url) URL.revokeObjectURL(gone.url);
  }
}

/** How many rasters are held, and how many of those nothing shows (tests). */
export function materialRasterStats() {
  return { held: rasters.size, unused: unused.length };
}
