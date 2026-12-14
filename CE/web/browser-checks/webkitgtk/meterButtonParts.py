# meterButtonParts.py — the Meter's and the Button's parts, words and lamps, checked in WebKitGTK,
# the engine the app and the plug-in run on off Windows.
#
# The browser checks (meterShowcase.mjs, buttonShowcase.mjs) run Chromium, which Playwright drives;
# Playwright has no WebKitGTK, and WebKit has drawn SVG its own way before (CLAUDE.md, "WebKitGTK
# draws SVG differently"). So the same scenarios run here, in a WebKit2 4.1 WebView, against the
# editor on the Vite dev server: meterButtonParts.js, run in the page, opens each panel, plays it in
# Preview, and says what WebKit drew. What it checks is listed at the top of that file.
#
# The page asks for what it cannot do itself through the title: CMD:{"shot":"name"} for a picture of
# the window (ImageMagick's import), CMD:{"click":[x,y]} for a real click through xdotool ("move",
# "down" and "up" for the pointer alone, a press and a release; "scroll": "down" or "up" for a wheel
# notch where the pointer is), CMD:{"log":"text"} for a line of
# progress, and DONE when it is finished, its
# checks in window.__report (and any notes, such as frame rates, in its `notes`).
#
# Needs python3-gi with WebKit2 4.1, Xvfb, ImageMagick and xdotool:
#
#   (cd CE/web && npx vite --port 5180 --strictPort &)
#   Xvfb :97 -screen 0 1800x1200x24 &
#   DISPLAY=:97 WEBKIT_DISABLE_COMPOSITING_MODE=1 WEBKIT_DISABLE_DMABUF_RENDERER=1 LIBGL_ALWAYS_SOFTWARE=1 \
#     python3.12 CE/web/browser-checks/webkitgtk/meterButtonParts.py http://127.0.0.1:5180/ /tmp/webkit-shots
#
# python3.12 because that is the version Ubuntu's python3-gi is built for. Exit code 0 when every
# check passed; the pictures are left in the directory given, to be looked at.
#
# A third argument names another scenario in this folder: lcdScreen.js holds the LCD's Screen
# effects, keyboardKeys.js the Keyboard's keys, pixelScreen.js the Pixel Display's Screen effects,
# envelopeMotion.js the Envelope's motion, joystickMotion.js the XY pad's, stepSequencerMotion.js the
# Step Sequencer's, wheelMotion.js the pitch and mod wheels', drumPadMotion.js the Drum Pads',
# crossfaderMotion.js the Crossfader's, chordArpMotion.js the Chord Pad's and the Arp's, noteRibbonMotion.js
# the Note Ribbon's, transportMotion.js the Transport's, matrixMotion.js the Matrix's, looperMotion.js the
# Looper's, macroMotion.js the Macro's, turingMotion.js the Turing machine's,
# recorderMotion.js the Recorder's, orbitMotion.js the Orbit's, kineticMotion.js the Kinetic's, constellationMotion.js
# the Constellation's, timbreMotion.js the Timbre's, routerMotion.js the Router's, phraseMotion.js the
# Phrase's, setlistMotion.js the Setlist's, harmoniserMotion.js the Harmoniser's, splitZoneMotion.js the
# Split Zone's, constraintMotion.js the Constraint's, numpadMotion.js the Numpad's, panicMotion.js the
# Panic's, stripMotion.js the Touch strip's, labelMotion.js the Label's, comboboxMotion.js the Combobox's, listboxMotion.js the Listbox's, textInputMotion.js the Text input's, spinnerMotion.js the Number's and the Range's, progressMotion.js the Progress bar's, shapeMotion.js the Shape's, tabContainerMotion.js the Tab container's, scrollAreaMotion.js the Scroll area's, imageMotion.js the Image's, frameMotion.js the Group's and the Container's, menuBarMotion.js the Menu Bar's, showpiecePerf.js the Showpieces' frame rates under a real hand. It needs a wider screen, as the editor's side panels
# would cover the panel's right side:
#
#   Xvfb :97 -screen 0 2400x1300x24 &
#   DISPLAY=:97 ... python3.12 CE/web/browser-checks/webkitgtk/meterButtonParts.py http://127.0.0.1:5180/ /tmp/webkit-shots lcdScreen.js
import json, os, subprocess, sys
import gi
gi.require_version('Gtk', '3.0'); gi.require_version('WebKit2', '4.1')
from gi.repository import GLib, Gtk, WebKit2

URL, OUT = sys.argv[1], sys.argv[2]
SCENARIO_FILE = sys.argv[3] if len(sys.argv) > 3 else 'meterButtonParts.js'
WIDTH, HEIGHT = (2200, 1200) if SCENARIO_FILE in ('lcdScreen.js', 'keyboardKeys.js', 'pixelScreen.js', 'envelopeMotion.js', 'joystickMotion.js', 'stepSequencerMotion.js', 'wheelMotion.js', 'drumPadMotion.js', 'crossfaderMotion.js', 'chordArpMotion.js', 'noteRibbonMotion.js', 'transportMotion.js', 'matrixMotion.js', 'looperMotion.js', 'macroMotion.js', 'turingMotion.js', 'recorderMotion.js', 'orbitMotion.js', 'kineticMotion.js', 'constellationMotion.js', 'timbreMotion.js', 'routerMotion.js', 'phraseMotion.js', 'setlistMotion.js', 'harmoniserMotion.js', 'splitZoneMotion.js', 'constraintMotion.js', 'numpadMotion.js', 'panicMotion.js', 'stripMotion.js', 'labelMotion.js', 'comboboxMotion.js', 'listboxMotion.js', 'textInputMotion.js', 'spinnerMotion.js', 'progressMotion.js', 'shapeMotion.js', 'tabContainerMotion.js', 'scrollAreaMotion.js', 'imageMotion.js', 'frameMotion.js', 'menuBarMotion.js', 'showpiecePerf.js') else (1700, 1100)
os.makedirs(OUT, exist_ok=True)
HERE = os.path.dirname(os.path.abspath(__file__))
PANELS_DIR = os.path.join(HERE, '../../../panels/Components')
PANELS = {key: open(os.path.join(PANELS_DIR, path), encoding='utf-8').read() for key, path in {
    'reactor': '../Showpieces/Reactor.cepanel',
    'night-drive': '../Showpieces/Night Drive.cepanel',
    'deep-zoom': '../Showpieces/Deep Zoom.cepanel',
    'storm': '../Showpieces/Storm.cepanel',
    'segments': 'Meter/Meter Segments.cepanel',
    'words': 'Meter/Meter Words.cepanel',
    'level': 'Meter/Meter Level.cepanel',
    'thrown': 'Button/Button Thrown.cepanel',
    'lcd-power': 'LCD/LCD Power & Backlight.cepanel',
    'lcd-change': 'LCD/LCD Change.cepanel',
    'lcd-pages': 'LCD/LCD Pages.cepanel',
    'kb-travel': 'Keyboard/Keyboard Travel.cepanel',
    'kb-light': 'Keyboard/Keyboard Light.cepanel',
    'kb-together': 'Keyboard/Keyboard Together.cepanel',
    'kb-words': 'Keyboard/Keyboard Words.cepanel',
    'px-power': 'Pixel Display/Pixel Display Power & Backlight.cepanel',
    'px-change': 'Pixel Display/Pixel Display Change.cepanel',
    'px-pages': 'Pixel Display/Pixel Display Pages.cepanel',
    'px-phosphor': 'Pixel Display/Pixel Display Phosphor.cepanel',
    'env-shape': 'Envelope/Envelope Shape.cepanel',
    'env-stages': 'Envelope/Envelope Stages.cepanel',
    'env-trace': 'Envelope/Envelope Trace.cepanel',
    'env-edit': 'Envelope/Envelope Edit.cepanel',
    'joy-puck': 'XY pad/XY pad Puck.cepanel',
    'joy-trail': 'XY pad/XY pad Trail.cepanel',
    'joy-field': 'XY pad/XY pad Field.cepanel',
    'joy-corners': 'XY pad/XY pad Corners.cepanel',
    'joy-readout': 'XY pad/XY pad Readout.cepanel',
    'joy-demo': 'XY pad/XY pad Demo.cepanel',
    'seq-playhead': 'Step Sequencer/Step Sequencer Playhead.cepanel',
    'seq-trigger': 'Step Sequencer/Step Sequencer Trigger.cepanel',
    'seq-grid': 'Step Sequencer/Step Sequencer Grid.cepanel',
    'seq-words': 'Step Sequencer/Step Sequencer Words.cepanel',
    'seq-edit': 'Step Sequencer/Step Sequencer Edit.cepanel',
    'seq-demo': 'Step Sequencer/Step Sequencer Demo.cepanel',
    'wheel-wheel': 'Pitch and mod wheels/Pitch and mod wheels Wheel.cepanel',
    'wheel-light': 'Pitch and mod wheels/Pitch and mod wheels Light.cepanel',
    'wheel-readout': 'Pitch and mod wheels/Pitch and mod wheels Readout.cepanel',
    'wheel-trace': 'Pitch and mod wheels/Pitch and mod wheels Trace.cepanel',
    'wheel-demo': 'Pitch and mod wheels/Pitch and mod wheels Demo.cepanel',
    'drum-strike': 'Drum Pads/Drum Pads Strike.cepanel',
    'drum-light': 'Drum Pads/Drum Pads Light.cepanel',
    'drum-roll': 'Drum Pads/Drum Pads Roll.cepanel',
    'drum-words': 'Drum Pads/Drum Pads Words.cepanel',
    'drum-demo': 'Drum Pads/Drum Pads Demo.cepanel',
    'xfade-handle': 'Crossfader/Crossfader Handle.cepanel',
    'xfade-blend': 'Crossfader/Crossfader Blend.cepanel',
    'xfade-words': 'Crossfader/Crossfader Words.cepanel',
    'xfade-demo': 'Crossfader/Crossfader Demo.cepanel',
    'chord-chord': 'Chord Pad and Arp/Chord Pad and Arp Chord.cepanel',
    'chord-walk': 'Chord Pad and Arp/Chord Pad and Arp Walk.cepanel',
    'chord-words': 'Chord Pad and Arp/Chord Pad and Arp Words.cepanel',
    'chord-demo': 'Chord Pad and Arp/Chord Pad and Arp Demo.cepanel',
    'nr-touch': 'Note Ribbon/Note Ribbon Touch.cepanel',
    'nr-notes': 'Note Ribbon/Note Ribbon Notes.cepanel',
    'nr-glide': 'Note Ribbon/Note Ribbon Glide.cepanel',
    'nr-demo': 'Note Ribbon/Note Ribbon Demo.cepanel',
    'tr-beat': 'Transport/Transport Beat.cepanel',
    'tr-position': 'Transport/Transport Position.cepanel',
    'tr-tempo': 'Transport/Transport Tempo.cepanel',
    'tr-demo': 'Transport/Transport Demo.cepanel',
    'mx-routes': 'Matrix/Matrix Routes.cepanel',
    'mx-hand': 'Matrix/Matrix Hand.cepanel',
    'mx-demo': 'Matrix/Matrix Demo.cepanel',
    'lp-loop': 'Looper/Looper Loop.cepanel',
    'lp-curve': 'Looper/Looper Curve.cepanel',
    'lp-record': 'Looper/Looper Record.cepanel',
    'lp-demo': 'Looper/Looper Demo.cepanel',
    'mc-knob': 'Macro/Macro Knob.cepanel',
    'mc-lanes': 'Macro/Macro Lanes.cepanel',
    'mc-links': 'Macro/Macro Links.cepanel',
    'mc-demo': 'Macro/Macro Demo.cepanel',
    'tg-step': 'Turing machine/Turing machine Step.cepanel',
    'tg-chance': 'Turing machine/Turing machine Chance.cepanel',
    'tg-gate': 'Turing machine/Turing machine Gate.cepanel',
    'tg-demo': 'Turing machine/Turing machine Demo.cepanel',
    'rc-playback': 'Recorder/Recorder Playback.cepanel',
    'rc-record': 'Recorder/Recorder Record.cepanel',
    'rc-take': 'Recorder/Recorder Take.cepanel',
    'ob-paths': 'Orbit/Orbit Paths.cepanel',
    'ob-output': 'Orbit/Orbit Output.cepanel',
    'ob-demo': 'Orbit/Orbit Demo.cepanel',
    'kn-ball': 'Kinetic/Kinetic Ball.cepanel',
    'kn-walls': 'Kinetic/Kinetic Walls.cepanel',
    'kn-output': 'Kinetic/Kinetic Output.cepanel',
    'kn-demo': 'Kinetic/Kinetic Demo.cepanel',
    'cs-probe': 'Constellation/Constellation Probe.cepanel',
    'cs-stars': 'Constellation/Constellation Stars.cepanel',
    'cs-output': 'Constellation/Constellation Output.cepanel',
    'cs-demo': 'Constellation/Constellation Demo.cepanel',
    'ts-puck': 'Timbre/Timbre Puck.cepanel',
    'ts-anchors': 'Timbre/Timbre Anchors.cepanel',
    'ts-output': 'Timbre/Timbre Output.cepanel',
    'ts-demo': 'Timbre/Timbre Demo.cepanel',
    'rt-input': 'Router/Router Input.cepanel',
    'rt-curve': 'Router/Router Curve.cepanel',
    'rt-lanes': 'Router/Router Lanes.cepanel',
    'rt-demo': 'Router/Router Demo.cepanel',
    'ph-play': 'Phrase/Phrase Play.cepanel',
    'ph-shape': 'Phrase/Phrase Shape.cepanel',
    'ph-demo': 'Phrase/Phrase Demo.cepanel',
    'sl-change': 'Setlist/Setlist Change.cepanel',
    'sl-ahead': 'Setlist/Setlist Ahead.cepanel',
    'sl-demo': 'Setlist/Setlist Demo.cepanel',
    'hm-chord': 'Harmoniser/Harmoniser Chord.cepanel',
    'hm-keys': 'Harmoniser/Harmoniser Keys.cepanel',
    'hm-demo': 'Harmoniser/Harmoniser Demo.cepanel',
    'sz-route': 'Split Zone/Split Zone Route.cepanel',
    'sz-zones': 'Split Zone/Split Zone Zones.cepanel',
    'sz-demo': 'Split Zone/Split Zone Demo.cepanel',
    'ct-rule': 'Constraint/Constraint Rule.cepanel',
    'ct-bars': 'Constraint/Constraint Bars.cepanel',
    'ct-demo': 'Constraint/Constraint Demo.cepanel',
    'np-keys': 'Numpad/Numpad Keys.cepanel',
    'np-display': 'Numpad/Numpad Display.cepanel',
    'np-demo': 'Numpad/Numpad Demo.cepanel',
    'pn-alarm': 'Panic/Panic Alarm.cepanel',
    'pn-fire': 'Panic/Panic Fire.cepanel',
    'pn-demo': 'Panic/Panic Demo.cepanel',
    'st-touch': 'Touch strip/Touch strip Touch.cepanel',
    'st-light': 'Touch strip/Touch strip Light.cepanel',
    'st-readout': 'Touch strip/Touch strip Readout.cepanel',
    'st-demo': 'Touch strip/Touch strip Demo.cepanel',
    'lb-change': 'Label/Label Change.cepanel',
    'lb-ink': 'Label/Label Ink.cepanel',
    'lb-demo': 'Label/Label Demo.cepanel',
    'cb-open': 'Combobox/Combobox Open.cepanel',
    'cb-place': 'Combobox/Combobox Place.cepanel',
    'cb-demo': 'Combobox/Combobox Demo.cepanel',
    'lbx-select': 'Listbox/Listbox Select.cepanel',
    'lbx-hover': 'Listbox/Listbox Hover.cepanel',
    'lbx-rows': 'Listbox/Listbox Rows.cepanel',
    'lbx-demo': 'Listbox/Listbox Demo.cepanel',
    'ti-focus': 'Text input/Text input Focus.cepanel',
    'ti-type': 'Text input/Text input Type.cepanel',
    'ti-demo': 'Text input/Text input Demo.cepanel',
    'sp-number-step': 'Number/Number Step.cepanel',
    'sp-number-count': 'Number/Number Count.cepanel',
    'sp-number-demo': 'Number/Number Demo.cepanel',
    'sp-range-step': 'Range/Range Step.cepanel',
    'pg-fill': 'Progress bar/Progress bar Fill.cepanel',
    'pg-done': 'Progress bar/Progress bar Done.cepanel',
    'sh-line': 'Shape/Shape Line.cepanel',
    'sh-body': 'Shape/Shape Body.cepanel',
    'sh-demo': 'Shape/Shape Demo.cepanel',
    'tc-strip': 'Tab container/Tab container Strip.cepanel',
    'tc-page': 'Tab container/Tab container Page.cepanel',
    'tc-demo': 'Tab container/Tab container Demo.cepanel',
    'sa-content': 'Scroll area/Scroll area Content.cepanel',
    'sa-bar': 'Scroll area/Scroll area Bar.cepanel',
    'sa-demo': 'Scroll area/Scroll area Demo.cepanel',
    'im-picture': 'Image/Image Picture.cepanel',
    'im-light': 'Image/Image Light.cepanel',
    'im-demo': 'Image/Image Demo.cepanel',
    'fr-frame': 'Group and Container/Container Frame.cepanel',
    'fr-inside': 'Group and Container/Group Inside.cepanel',
    'fr-demo': 'Group and Container/Group Demo.cepanel',
    'mb-title': 'Menu Bar/Menu Bar Title.cepanel',
    'mb-demo': 'Menu Bar/Menu Bar Demo.cepanel',
    'cv-curve': 'Curve Display/Curve Display Curve.cepanel',
    'cv-dot': 'Curve Display/Curve Display Dot.cepanel',
    'cv-filter': 'Curve Display/Curve Display Filter.cepanel',
    'cv-eq': 'Curve Display/Curve Display EQ.cepanel',
    'cv-wave': 'Curve Display/Curve Display Wave.cepanel',
    'cv-demo': 'Curve Display/Curve Display Demo.cepanel',
}.items()}
SCENARIO = open(os.path.join(HERE, SCENARIO_FILE), encoding='utf-8').read()
DISPLAY = os.environ.get('DISPLAY', ':97')

window = Gtk.Window()
window.set_default_size(WIDTH, HEIGHT)
window.move(0, 0)
manager = WebKit2.UserContentManager()
# The app's modules for the scenario, through a loader made before anything runs (behaviourKit.mjs
# says why: a panel's scripts harden the page, after which eval refuses an import expression). It is
# made by a script element of the page's own: an import() written in a user script resolves against
# the user script, not the page, and fails.
LOADER = "const s = document.createElement('script'); s.textContent = 'window.__ceImport = (path) => import(path);'; (document.head || document.documentElement).appendChild(s); s.remove();"
manager.add_script(WebKit2.UserScript.new(
    LOADER + ' window.__PANELS = ' + json.dumps(PANELS) + ';',
    WebKit2.UserContentInjectedFrames.TOP_FRAME, WebKit2.UserScriptInjectionTime.START, None, None))
view = WebKit2.WebView.new_with_user_content_manager(manager)
window.add(view)
window.show_all()
result = {'code': 1}


def run(script):
    view.evaluate_javascript(script, -1, None, None, None, None, None)


def on_title(*_):
    title = view.get_title() or ''
    if title.startswith('CMD:'):
        cmd = json.loads(title[4:])
        if 'log' in cmd:
            print('  ..  ' + cmd['log'], flush=True)
        if 'shot' in cmd:
            subprocess.run(['import', '-window', 'root', '-crop', f'{WIDTH}x{HEIGHT}+0+0', '+repage',
                            os.path.join(OUT, cmd['shot'] + '.png')], env={**os.environ, 'DISPLAY': DISPLAY})
        if 'click' in cmd:
            x, y = cmd['click']
            origin = window.get_position()
            subprocess.run(['xdotool', 'mousemove', str(origin[0] + int(x)), str(origin[1] + int(y)), 'click', '1'],
                           env={**os.environ, 'DISPLAY': DISPLAY})
        for key, button in (('move', []), ('down', ['mousedown', '1']), ('up', ['mouseup', '1'])):
            if key in cmd:
                x, y = cmd[key]
                origin = window.get_position()
                subprocess.run(['xdotool', 'mousemove', str(origin[0] + int(x)), str(origin[1] + int(y))] + button,
                               env={**os.environ, 'DISPLAY': DISPLAY})
        # A real wheel notch where the pointer is (xdotool's buttons 5 and 4), down or up.
        if 'scroll' in cmd:
            subprocess.run(['xdotool', 'click', '5' if cmd['scroll'] == 'down' else '4'], env={**os.environ, 'DISPLAY': DISPLAY})
        run('window.__cmdDone && window.__cmdDone(); document.title = "";')
    elif title == 'DONE':
        # A title is cut at about a thousand characters, so the report is read from the page.
        view.evaluate_javascript('JSON.stringify(window.__report)', -1, None, None, None, on_report, None)


def on_report(_view, task, _data):
    report = json.loads(view.evaluate_javascript_finish(task).to_string())
    for check in report['checks']:
        print(('  ok  ' if check['ok'] else 'FAIL  ') + check['name'] + ('' if check['ok'] else '\n      ' + check['detail']), flush=True)
    for note in report.get('notes', []):
        print('      ' + note, flush=True)
    if report.get('error'):
        print('ERROR ' + report['error'], flush=True)
    result['code'] = 0 if report['checks'] and all(c['ok'] for c in report['checks']) and not report.get('error') else 1
    Gtk.main_quit()


def started():
    run(SCENARIO)
    return False


def on_load(_view, event):
    if event == WebKit2.LoadEvent.FINISHED:
        # The editor's modules compile on first load; the scenario waits for the app itself.
        GLib.timeout_add(3000, started)


view.connect('notify::title', on_title)
view.connect('load-changed', on_load)
GLib.timeout_add(20 * 60 * 1000, Gtk.main_quit)
view.load_uri(URL)
Gtk.main()
sys.exit(result['code'])
