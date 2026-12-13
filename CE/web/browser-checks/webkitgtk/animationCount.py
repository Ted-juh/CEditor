# animationCount.py — whether WebKitGTK carries a running CSS animation on when only its iteration
# count changes, which an animation's "Finish the round" asks of it (utils/keyframeAnimation.js
# releaseLoop; docs/design/animation-follow-ups.md). The app runs on WebKitGTK off Windows; the
# browser check browser-checks/animationFollowUps.mjs measures the same in Chromium.
#
# A page runs an 800 ms back-and-forth loop, changes its count to 2 at 1100 ms (the pointer leaving
# in the second round), and records every 50 ms the animation's name, its clock, its count and the
# element's opacity. Carried on, the clock goes on from where it was and the animation ends at the
# end of the pair, 1600 ms; started over, the clock would go back to 0.
#
# Needs python3-gi with WebKit2 4.1 and Xvfb:
#
#   Xvfb :97 -screen 0 1024x768x24 &
#   DISPLAY=:97 WEBKIT_DISABLE_COMPOSITING_MODE=1 WEBKIT_DISABLE_DMABUF_RENDERER=1 LIBGL_ALWAYS_SOFTWARE=1 \
#     python3.12 CE/web/browser-checks/webkitgtk/animationCount.py
#
# Prints the samples as JSON and exits 0 when it carried on and ended at the pair's end, 1 if not.
# WebKitGTK 2.52.6, 2026-12-02: carried on (its clock 1064 then 1113 across the change, the opacity
# rising on from 0.464) and ended at 1581 ms, back at full opacity.
import json, sys, gi
gi.require_version('Gtk', '3.0')
gi.require_version('WebKit2', '4.1')
from gi.repository import Gtk, WebKit2, GLib

PAGE = """<!doctype html><html><body style="margin:0;background:#222">
<style>@keyframes glow { 0% { opacity: 1 } 100% { opacity: 0.2 } }
#box { width: 200px; height: 200px; background: #3af; animation: glow 800ms linear 0ms infinite alternate none; }</style>
<div id="box"></div>
<script>
const box = document.getElementById('box');
const t0 = performance.now();
window.samples = [];
function sample() {
  const t = performance.now() - t0;
  const list = box.getAnimations();
  const a = list[0];
  window.samples.push({ t: Math.round(t), n: list.length, name: a ? a.animationName : null,
    clock: a ? Math.round(a.currentTime) : null, count: a ? a.effect.getTiming().iterations : null,
    state: a ? a.playState : null, opacity: Number(getComputedStyle(box).opacity).toFixed(3) });
  if (t < 2200) setTimeout(sample, 50); else window.done = true;
}
setTimeout(() => { box.style.animation = 'glow 800ms linear 0ms 2 alternate none'; }, 1100);
sample();
</script></body></html>"""

outcome = [1]
win = Gtk.Window()
win.set_default_size(400, 300)
view = WebKit2.WebView()
win.add(view)
win.show_all()
view.load_html(PAGE, 'http://localhost/')

def poll():
    def got(view, result):
        try:
            value = view.evaluate_javascript_finish(result)
            text = value.to_string() if hasattr(value, 'to_string') else value.get_js_value().to_string()
        except Exception as error:
            print('error', error); Gtk.main_quit(); return
        if text and text != 'null' and text != 'undefined':
            print(text)
            samples = json.loads(text)
            before = [s for s in samples if 1000 < s['t'] < 1100 and s['n']]
            after = [s for s in samples if 1100 < s['t'] < 1500 and s['n']]
            ended = [s for s in samples if s['t'] > 1750]
            carried = bool(before and after) and after[0]['clock'] > before[-1]['clock'] and after[0]['count'] == 2
            stopped = bool(ended) and all(s['n'] == 0 for s in ended)
            print('carried on' if carried else 'STARTED OVER', '; ended at the pair' if stopped else '; did NOT end', file=sys.stderr)
            outcome[0] = 0 if carried and stopped else 1
            Gtk.main_quit()
        else:
            GLib.timeout_add(200, poll)
    view.evaluate_javascript("window.done ? JSON.stringify(window.samples) : null", -1, None, None, None, got)
    return False

GLib.timeout_add(500, poll)
GLib.timeout_add(15000, lambda: (print('timeout'), Gtk.main_quit()))
print('webkit', WebKit2.get_major_version(), WebKit2.get_minor_version(), WebKit2.get_micro_version(), file=sys.stderr)
Gtk.main()
sys.exit(outcome[0])
