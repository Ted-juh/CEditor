# panelMaterial.py — a panel's finish, measured in WebKitGTK, the engine the app runs on off Windows.
#
# browser-checks/panelMaterial.mjs holds the bitmap to the live filter in Chromium. What it is FOR
# only shows here: WebKitGTK without compositing re-ran a live panel filter under every repaint, and
# a hammertone panel with four bars sweeping it drew 6 frames in 3 s where Gemstone (no finish) drew
# 185 (2026-11-29). For each set, on the edit and the preview surface, this mounts the panel with
# the live filter and snapshots it, then lets it raster and snapshots that, then counts
# requestAnimationFrame callbacks over 3 s with four bars moving. It prints the frame rates and how
# far the rastered picture is from WebKit's own live one (they differ by design: see the header of
# utils/materialRaster.js), and fails when a finished set is not rastered or draws at under three
# quarters of the rate of the unfinished one.
#
# Needs python3-gi with WebKit2 4.1 (gir1.2-webkit2-4.1), GdkPixbuf, and a display (Xvfb works):
#
#   (cd CE/web && npx vite --config browser-checks/vite.config.mjs --port 5310 --strictPort &)
#   Xvfb :97 & DISPLAY=:97 WEBKIT_DISABLE_COMPOSITING_MODE=1 WEBKIT_DISABLE_DMABUF_RENDERER=1 \
#     LIBGL_ALWAYS_SOFTWARE=1 python3.12 CE/web/browser-checks/webkitgtk/panelMaterial.py \
#     http://127.0.0.1:5310/panelMaterial.html [out-dir] [sets] [scale] [layout]
#
# sets defaults to laboratory,reel,tolex,machined,lever-dial,obsidian,ember,gemstone; the last one
# with no finish is the reference. layout is `controls` (the default: a section across the panel and
# a row of controls in it, as a real panel is), `section` (the section alone) or `bare` (the panel
# alone). out-dir keeps the snapshots (<set>-<surface>-live/raster.png).
#
# On 2026-11-29: bare, every finished set 185-187 frames in 3 s once the panel was rastered; with a
# section, Laboratory and Reel went back to 6-7 until sections' light was drawn once too; then, with
# the section and the controls, every finished set 184-187 on both surfaces and Gemstone 186.
import json, os, sys, tempfile
import gi
gi.require_version('Gtk', '3.0'); gi.require_version('Gdk', '3.0'); gi.require_version('WebKit2', '4.1')
gi.require_version('GdkPixbuf', '2.0')
from gi.repository import Gdk, GdkPixbuf, GLib, Gtk, WebKit2

URL = sys.argv[1]
OUT = sys.argv[2] if len(sys.argv) > 2 else tempfile.mkdtemp(prefix='panelMaterial-')
SETS = sys.argv[3] if len(sys.argv) > 3 else 'laboratory,reel,tolex,machined,lever-dial,obsidian,ember,gemstone'
SCALE = float(sys.argv[4]) if len(sys.argv) > 4 else 1
LAYOUT = sys.argv[5] if len(sys.argv) > 5 else 'controls'
os.makedirs(OUT, exist_ok=True)

SCENARIO = r"""
(async (sets, scale, layout) => {
  const snapWaiters = {}; let seq = 0;
  window.__snapDone = (n) => snapWaiters[n]?.();
  const snap = (name) => new Promise((resolve) => { const n = ++seq; snapWaiters[n] = resolve; document.title = 'SNAP ' + n + ' ' + name; });
  const wait = (ms) => new Promise((r) => setTimeout(r, ms));
  try {
    for (let i = 0; i < 3000 && !window.__panelMaterial; i++) await wait(100);
    const pm = window.__panelMaterial;
    const width = Math.round(1200 / scale), height = Math.round(600 / scale);
    const types = ['Button', 'ToggleButton', 'Meter', 'Envelope', 'Combobox', 'Knob', 'Listbox'];
    const shape = { group: layout !== 'bare', types: layout === 'controls' ? types : null };
    const settle = async (setId) => {
      await pm.rasterReady(setId === 'gemstone' ? 300 : 60000);
      if (layout !== 'bare') await pm.lightsReady(setId === 'gemstone' ? 300 : 60000);
    };
    const rows = [];
    for (const setId of sets) {
      for (const mode of ['edit', 'preview']) {
        const row = { setId, mode };
        pm.show({ setId, mode, raster: false, scale, width, height, ...shape }); pm.hideMovers(); await wait(800);
        await snap(`${setId}-${mode}-live`);
        pm.show({ setId, mode, raster: true, scale, width, height, ...shape });
        const t0 = performance.now(); await settle(setId); row.ready = { ms: Math.round(performance.now() - t0) };
        row.box = pm.box(); pm.hideMovers(); await wait(500);
        await snap(`${setId}-${mode}-raster`);
        pm.show({ setId, mode, raster: true, scale, width, height, ...shape });
        await settle(setId); await wait(300);
        Object.assign(row, await pm.frames(3000), { raster: pm.layer().raster, live: pm.lights().liveMaterials });
        rows.push(row);
      }
    }
    window.__result = JSON.stringify(rows);
  } catch (e) { window.__result = JSON.stringify({ error: String(e && e.stack || e) }); }
  document.title = 'DONE';
})(%s, %s, %s);
""" % (json.dumps(SETS.split(',')), json.dumps(SCALE), json.dumps(LAYOUT))

result = {}
view = WebKit2.WebView()
win = Gtk.Window(); win.set_default_size(1300, 700); win.add(view); win.show_all()

def snap(n, name):
    gdkwin = view.get_window()
    pix = Gdk.pixbuf_get_from_window(gdkwin, 0, 0, gdkwin.get_width(), gdkwin.get_height())
    if pix: pix.savev(os.path.join(OUT, name + '.png'), 'png', [], [])
    view.evaluate_javascript(f'window.__snapDone({n})', -1, None, None, None, None, None)
    return False

def on_title(*_):
    title = view.get_title() or ''
    if title == 'DONE':
        def got(v, res, _):
            result['rows'] = json.loads(v.evaluate_javascript_finish(res).to_string()); Gtk.main_quit()
        view.evaluate_javascript('window.__result', -1, None, None, None, got, None)
    elif title.startswith('SNAP '):
        _, n, name = title.split(' ', 2)
        GLib.timeout_add(400, snap, int(n), name)   # a moment for the frame to reach the screen
view.connect('notify::title', on_title)

started = [False]
def on_load(v, event):
    if event == WebKit2.LoadEvent.FINISHED and not started[0]:
        started[0] = True
        v.evaluate_javascript(SCENARIO, -1, None, None, None, None, None)
view.connect('load-changed', on_load)
GLib.timeout_add_seconds(1200, lambda: (result.update(timedOut=True), Gtk.main_quit()))
view.load_uri(URL)
Gtk.main()

def difference(a, b, box):
    pa, pb = GdkPixbuf.Pixbuf.new_from_file(a), GdkPixbuf.Pixbuf.new_from_file(b)
    sa, ca, da = pa.get_rowstride(), pa.get_n_channels(), pa.get_pixels()
    sb, cb, db = pb.get_rowstride(), pb.get_n_channels(), pb.get_pixels()
    x0, y0 = round(box['x']), round(box['y'])
    x1, y1 = min(pa.get_width(), round(box['x'] + box['width'])), min(pa.get_height(), round(box['y'] + box['height']))
    worst = total = n = 0
    for y in range(y0, y1, 2):            # every other row and column: plenty for a mean
        for x in range(x0, x1, 2):
            d = max(abs(da[y * sa + x * ca + k] - db[y * sb + x * cb + k]) for k in range(3))
            worst = max(worst, d); total += d; n += 1
    return worst, total / max(1, n)

failures = []
rows = result.get('rows')
if not isinstance(rows, list):
    print('no result', result.get('rows', result)); sys.stdout.flush(); os._exit(1)
reference = {r['mode']: r['count'] for r in rows if r['setId'] == 'gemstone'}
for r in rows:
    worst, mean = difference(os.path.join(OUT, f"{r['setId']}-{r['mode']}-live.png"), os.path.join(OUT, f"{r['setId']}-{r['mode']}-raster.png"), r['box'])
    finished = r['setId'] != 'gemstone'
    ok = not finished or (r['raster'] and r['live'] == 0 and (not reference.get(r['mode']) or r['count'] >= 0.75 * reference[r['mode']]))
    if not ok: failures.append(f"{r['setId']} {r['mode']}")
    print(f"  {'PASS' if ok else 'FAIL'}  {r['setId']:<11} {r['mode']:<8} {r['count']:>4} frames in {r['ms']} ms"
          f"  {'rastered in ' + str(r['ready']['ms']) + ' ms' if r['raster'] else 'no finish' if not finished else 'NOT RASTERED'}"
          f"{', ' + str(r['live']) + ' material filters still live' if r['live'] else ''}"
          f"  (against WebKit's live filter: max {worst}, mean {mean:.2f})")
print(f'snapshots in {OUT}')
# os._exit, as fontWorker.py: WebKitGTK crashes in its own teardown when the interpreter unwinds.
sys.stdout.flush()
os._exit(1 if failures else 0)
