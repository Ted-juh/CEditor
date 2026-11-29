/**
 * materialRaster.js — a panel's lit finish, drawn once into a bitmap.
 *
 * WHY. A material is an SVG filter (utils/materialFilter.js): noise, read as a height map, lit by a
 * lamp. Left live under the panel, the engine runs it again for every region it repaints, and
 * anything that moves on the panel (a meter, a playhead, a knob being turned) repaints a region
 * every frame. WebKitGTK without compositing, which is the app off Windows under software
 * rendering, re-runs the whole chain for each of those regions: measured on 2026-11-29, four bars
 * sweeping a 1200×600 Laboratory panel (hammer, strength 80) drew 6 frames in 3 s, the same panel
 * on Gemstone (no finish) 185. Lever-dial's faint brush (strength 16) drew 11. The finish never
 * changes while things move over it, so it is drawn once, here, and the surface paints the result.
 *
 * WHAT. The page's own `<filter>` element, the one MaterialFilter.svelte renders for the panel
 * (copied, not rewritten, so the bitmap cannot disagree with the filter it stands for), applied to
 * a rectangle of the layer's own colour in an SVG image; that image drawn onto a canvas at the
 * resolution the panel is on screen, and the canvas kept as a PNG behind a `blob:` URL. The
 * surface's solid layer takes it as its background-image, so no filter is on screen at all.
 *
 * WHAT IT IS NOT. Not a second renderer: the browser's own filter makes the pixels, once. And not
 * a picture: File → Export Picture draws at up to 4×, and a bitmap made for the screen would come
 * out enlarged. So the layer carries `data-picture-style` (utils/domPicture.js), the live filter,
 * which the picture's copy draws instead.
 *
 * Anything that fails (an engine that will not draw the image, a canvas it will not read back)
 * leaves the surface on the live filter: slower where it was slow, never wrong.
 *
 * WHAT IT LOOKS LIKE. In Chromium (WebView2) the bitmap is the live filter's picture to the pixel,
 * at every zoom and density tried (browser-checks/panelMaterial.mjs). WebKitGTK draws the filter
 * two ways, and they differ: in an SVG image, as here, it agrees with Chromium (within 9 levels,
 * every kind, 900×450 at 1×); as a CSS filter on an HTML element, the old way, it did not, by up to
 * 62 levels on blast and 45 on hammer, 4 or fewer on brushed, glass and rubber (2026-11-29, WebKitGTK
 * 2.52.6). So off Windows a hammertone or bead-blast panel now looks as it does on Windows, and
 * slightly different from how WebKit used to draw it.
 */

const SVG_NS = 'http://www.w3.org/2000/svg';

/**
 * The most pixels one raster may have. Chromium and WebKit both cap a filter's own working area at
 * 4096 × 4096 and lower its resolution beyond it (FilterEffect's maxFilterArea), so a live filter on
 * a panel larger than that on screen was never at full resolution either.
 */
export const MAX_RASTER_PIXELS = 4096 * 4096;

/** How long a raster nobody shows is kept, for the surface that comes back (edit ⇄ preview). */
const RETAINED = 4;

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
 */
export function materialRasterSvg({ filterMarkup, filterId, width, height, fill, resolution = 1 }) {
  const { pixelWidth, pixelHeight } = rasterPixels(width, height, resolution);
  return `<svg xmlns="${SVG_NS}" width="${pixelWidth}" height="${pixelHeight}" viewBox="0 0 ${width} ${height}" preserveAspectRatio="none">`
    + `<defs>${filterMarkup}</defs>`
    + `<rect x="0" y="0" width="${width}" height="${height}" fill="${fill}" filter="url(#${filterId})"/>`
    + '</svg>';
}

/** Everything a raster depends on, as one string: equal keys draw identical pixels. */
export function materialRasterKey({ filterMarkup, width, height, fill, resolution }) {
  return JSON.stringify([filterMarkup, width, height, fill, resolution]);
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
  const onScreen = layer.getBoundingClientRect().width / width;
  const resolution = rasterResolution(width, height, onScreen, globalThis.devicePixelRatio || 1);
  return { filterMarkup, filterId: 'material', width, height, fill, resolution };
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

/** One user fewer. A raster no surface shows is kept a while (RETAINED), then revoked. */
export function releaseMaterialRaster(key) {
  const entry = rasters.get(key);
  if (!entry) return;
  entry.users = Math.max(0, entry.users - 1);
  if (entry.users > 0) return;
  unused.push(key);
  while (unused.length > RETAINED) {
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
