/**
 * behaviourKit.mjs — the measurement primitives for the deep behavioural pass.
 *
 * WHY THIS FILE EXISTS. The first QA pass proved that properties can be written and that controls
 * mount. Neither is behaviour, and the user said so. Writing `Envelope.curve = 'exponential'` and
 * observing that the DOM changed proves the renderer re-ran; it does not prove the curve bends. A
 * hash of innerHTML is the worst of both: it goes green for a change of any kind, including a wrong
 * one, and it cannot say what it saw.
 *
 * So everything here returns STRUCTURE with numbers in it, which a check then asserts exact
 * expectations against:
 *
 *   geo()    the control's SVG as a list of shapes, each with its numeric attributes and resolved
 *            paint. Comparable, diffable, and specific enough to say "the third rect is 42px wide".
 *   pixel()  the rasterised colour at a point, for properties whose effect is paint rather than
 *            shape. Real rasterisation — the SVG is serialised and drawn into a canvas — because a
 *            fill attribute is what was ASKED for and a pixel is what happened.
 *   ports()  the fan-out values a multi-port control currently exposes: the actual numbers that
 *            reach a device parameter.
 *   notes()  every note the panel played, from the one funnel they all pass through, each
 *            stamped with the moment it left — so a rhythm can be measured and not merely counted.
 *   reopen() serialise the panel to the on-disk format, deserialise it, and OPEN IT AS A PANEL, so
 *            the measurement afterwards goes through the real renderer over a real reload. A model
 *            round-trip that never reaches a renderer is not evidence that anything still works.
 */
import { chromium } from 'playwright-core';
import { createServer } from 'vite';
import { fileURLToPath } from 'node:url';
import { appendFileSync } from 'node:fs';
import { join } from 'node:path';
import { chromiumLaunchOptions, DEV_SERVER_FIRST_LOAD_MS } from './chromiumLaunch.mjs';

const root = fileURLToPath(new URL('..', import.meta.url));

/**
 * `controlSet` names the set every panel this kit opens starts on ('' keeps the user's default).
 *
 * A check that measures an instrument's own drawing passes 'graphite'. Since 9480d740 a new panel
 * starts on Graphite Studio, and a set dresses its instruments: a Meter or a step grid in one of the
 * set's forms, an LCD as the set's kind of screen (no backlight and no ghost cells on a black one), a
 * palette colour taken as that voice of the set. All by design, and none of it what a check that
 * finds the step head by Graphite's yellow or the level by `.meter-clip` is measuring. Plain
 * Graphite is the factory drawing those checks describe; how a set dresses an instrument is checked
 * where sets are (setSwatches, anatomyForms, macroSetKnob).
 *
 * CE_KIT_CONTINUE=1 in the environment records a failed row and goes on rather than stopping at it,
 * printing each as it happens: one run lists every row a change broke, not just the first.
 */
export async function boot({ width = 1700, height = 1000, controlSet = '' } = {}) {
  const server = process.env.CE_BEHAVIOUR_URL ? null : await createServer({
    root, configFile: join(root, 'vite.config.js'),
    server: { host: '127.0.0.1', port: 0, strictPort: false },
  });
  if (server) await server.listen();
  const url = process.env.CE_BEHAVIOUR_URL || `http://127.0.0.1:${server.httpServer.address().port}/`;
  const browser = await chromium.launch(chromiumLaunchOptions({ channel: 'msedge' }));
  const page = await browser.newPage({ viewport: { width, height } });
  const failures = [];
  page.on('pageerror', (error) => failures.push(String(error).split('\n')[0]));
  // The app's modules, for page.evaluate, through a loader made before anything runs. Enabling a
  // panel's scripts hardens the page (the script sandbox's lockdown), and page.evaluate goes through
  // the page's eval, which then refuses any source containing an import expression: every helper
  // here that loaded a store with import() failed from that moment. The loader was made beforehand,
  // so it keeps working, and a helper's source names __ceImport, not import.
  await page.addInitScript(() => { window.__ceImport = (path) => import(path); });
  // Run by runAll.mjs, which records what a check rests on (checkDeps.mjs): which of the editor's
  // files this check ran code in, a function called and not merely loaded. Started before the first
  // load, or what the editor runs as it starts would read as never run.
  const record = process.env.CONSPIRE_CHECK_RECORD;
  if (record) await page.coverage.startJSCoverage({ resetOnNavigation: false, reportAnonymousScripts: false });

  // The first load compiles the editor's modules, and in a split run (parallelSlots.mjs) builds the
  // worker's own dependency cache too: on CI's runner that went past Playwright's 30 s default.
  await page.goto(url, { waitUntil: 'networkidle', timeout: DEV_SERVER_FIRST_LOAD_MS });
  await page.waitForSelector('.app', { timeout: 60000 });
  // CONSPIRE_CPU_THROTTLE=4 runs the page's CPU four times slower from here (after the first load,
  // which would otherwise take minutes): CI's runner, here, for a check that passes on a quiet machine
  // and fails there. At 4 the frames come 50 to 150 ms apart while a panel opens.
  const throttle = Number(process.env.CONSPIRE_CPU_THROTTLE);
  if (throttle > 1) {
    const cdp = await page.context().newCDPSession(page);
    await cdp.send('Emulation.setCPUThrottlingRate', { rate: throttle });
  }
  await page.waitForTimeout(150);

  // One tap on every note the panel plays, installed before anything is inserted.
  await page.evaluate(async () => {
    const { noteOutputEvents } = await window.__ceImport('/src/CE_Application/stores/noteOutput.js');
    window.__notes = [];
    noteOutputEvents.subscribe((v) => { for (const e of v.events ?? []) window.__notes.push({ ...e, at: performance.now() }); });
  });

  const kit = new Kit(page, failures, controlSet);
  kit.cpuThrottle = throttle > 1 ? throttle : 1;
  kit.close = async () => {
    if (record) {
      // One line a script: whether any function in it ran (the first is the module's own body,
      // which every loaded script runs), how many it has, and where it was served from.
      const lines = (await page.coverage.stopJSCoverage().catch(() => [])).map((entry) => {
        const ran = entry.functions.slice(1).some((fn) => fn.ranges[0]?.count > 0);
        return `c ${ran ? 'ran' : 'idle'} ${entry.functions.length - 1} ${decodeURIComponent(new URL(entry.url).pathname)}`;
      });
      if (lines.length) appendFileSync(record, `${lines.join('\n')}\n`);
    }
    await browser.close(); if (server) await server.close();
  };
  return kit;
}

class Kit {
  constructor(page, failures, controlSet = '') { this.page = page; this.failures = failures; this.controlSet = controlSet; }

  settle(ms = 110) { return this.page.waitForTimeout(ms); }

  /** A panel of its own. Isolation is not tidiness: clocks, the note funnel and the fan-out bus are
   *  all panel-wide, so a control left running three checks ago is indistinguishable from the one
   *  under test. On the kit's control set when it has one (see boot). */
  async fresh() {
    await this.page.evaluate(async (set) => {
      if (set) {
        const { defaultControlSetId } = await window.__ceImport('/src/CE_Application/stores/runtimePreferences.js');
        defaultControlSetId.set(set);
      }
      const { addPanel } = await window.__ceImport('/src/CE_Application/stores/panels.js');
      addPanel();
    }, this.controlSet);
    await this.settle();
  }

  async preview(on) {
    await this.page.evaluate(async (on) => {
      const { setPreviewModeEnabled } = await window.__ceImport('/src/CE_Application/stores/interactionPreview.js');
      setPreviewModeEnabled(on);
    }, on);
    await this.settle();
  }

  /**
   * Call one script command as a panel script would: `family` is the component module it comes from
   * (ce.components.<family>), declared on the panel if it is not yet, and `member` its short name.
   * Returns what the command returned.
   */
  script(family, member, ...args) {
    return this.page.evaluate(async ({ family, member, args }) => {
      const { panels, activePanelId, updatePanel } = await import('/src/CE_Application/stores/panels.js');
      const get = (st) => { let v; st.subscribe((x) => { v = x; })(); return v; };
      const panel = get(panels).find((p) => p.id === get(activePanelId));
      const wanted = `ce.components.${family}`;
      const declared = panel.scripting?.modules ?? [];
      if (!declared.includes(wanted)) {
        updatePanel(panel.id, { scripting: { ...(panel.scripting ?? {}), modules: [...declared, wanted] } });
      }
      const api = (await import('/src/CE_Application/scripting/panelRuntime.js')).scriptApiForTesting('', 'behaviour-check');
      return api[member](...args);
    }, { family, member, args });
  }

  /** Insert a control and apply a property patch. Returns its id. */
  async make(type, patch = {}) {
    const id = await this.page.evaluate(async ({ type }) => {
      const { panels } = await window.__ceImport('/src/CE_Application/stores/panels.js');
      const { addControl } = await window.__ceImport('/src/CE_Application/stores/controls.js');
      const get = (s) => { let v; s.subscribe((x) => { v = x; })(); return v; };
      const flat = (cs, out = []) => { for (const c of cs ?? []) { out.push(c);
        const kids = c?._children?.Children?._children; if (kids) flat(Object.values(kids), out); } return out; };
      const all = () => flat(get(panels).flatMap((p) => p.controls ?? []));
      const before = new Set(all().map((c) => c._children.Core.id));
      addControl(type);
      const made = all().find((c) => !before.has(c._children.Core.id));
      return made ? made._children.Core.id : '';
    }, { type });
    if (!id) throw new Error(`${type}: addControl produced nothing`);
    await this.settle();
    if (Object.keys(patch).length) await this.set(id, patch);
    return id;
  }

  async set(id, patch) {
    await this.page.evaluate(async ({ id, patch }) => {
      const { updateControlProperty } = await window.__ceImport('/src/CE_Application/stores/controls.js');
      for (const [path, value] of Object.entries(patch)) updateControlProperty(id, path, value);
    }, { id, patch });
    await this.settle();
  }

  read(id, path) {
    return this.page.evaluate(async ({ id, path }) => {
      const { panels } = await window.__ceImport('/src/CE_Application/stores/panels.js');
      const get = (s) => { let v; s.subscribe((x) => { v = x; })(); return v; };
      const flat = (cs, out = []) => { for (const c of cs ?? []) { out.push(c);
        const kids = c?._children?.Children?._children; if (kids) flat(Object.values(kids), out); } return out; };
      // THE ACTIVE PANEL FIRST. Reopening a saved panel keeps every control id, so two open panels
      // hold controls with the SAME id — and a search across all panels returns the one that is not
      // on screen. Reading the old copy while dragging the new one reports a working control as
      // broken, which is exactly what it did before this line existed.
      const { activePanelId } = await window.__ceImport('/src/CE_Application/stores/panels.js');
      const live = get(panels).find((p) => p.id === get(activePanelId));
      const pool = live ? flat(live.controls ?? []) : [];
      const c = pool.find((x) => x._children.Core.id === id)
        ?? flat(get(panels).flatMap((p) => p.controls ?? [])).find((x) => x._children.Core.id === id);
      let node = c?._children;
      for (const part of String(path).split('.')) node = node?.[part] ?? node?._children?.[part];
      return node === undefined ? null : JSON.parse(JSON.stringify(node));
    }, { id, path });
  }

  /**
   * The control's SVG as comparable structure: every shape with its numeric attributes and the
   * paint that actually resolved. `text` carries the glyphs, because a label IS the behaviour for
   * every `show…` and `format…` property in the catalogue.
   */
  geo(id) {
    return this.page.evaluate((id) => {
      const el = document.querySelector(`[data-control-id="${id}"]`);
      if (!el) return null;
      const KEYS = ['x', 'y', 'width', 'height', 'cx', 'cy', 'r', 'rx', 'ry',
        'x1', 'y1', 'x2', 'y2', 'points', 'd', 'transform', 'stroke-width', 'stroke-dasharray',
        'font-size', 'text-anchor', 'fill-opacity', 'stroke-opacity'];
      const num = (v) => (v != null && v !== '' && Number.isFinite(Number(v)) ? Number(v) : v);
      return [...el.querySelectorAll('svg, svg *')].map((n) => {
        const a = {};
        for (const k of KEYS) { const v = n.getAttribute(k); if (v != null) a[k] = num(v); }
        const cs = getComputedStyle(n);
        return {
          tag: n.tagName,
          cls: String(n.getAttribute('class') ?? '').split(/\s+/).filter((c) => c && !c.startsWith('s-')).join(' '),
          fill: n.getAttribute('fill') ?? cs.fill,
          stroke: n.getAttribute('stroke') ?? cs.stroke,
          opacity: n.getAttribute('opacity') ?? '',
          text: n.tagName === 'text' ? (n.textContent ?? '').trim() : undefined,
          ...a,
        };
      });
    }, id);
  }

  /**
   * The control's HTML children as comparable structure. Several renderers — the Mod Matrix, every
   * custom component — draw with positioned divs rather than SVG, and `geo()` cannot see them. Each
   * entry carries the class, the glyphs, the box RELATIVE TO THE CONTROL (so it is comparable
   * across runs and after a reopen) and the paint that actually resolved.
   */
  dom(id, selector = '*') {
    return this.page.evaluate(({ id, selector }) => {
      const el = document.querySelector(`[data-control-id="${id}"]`);
      if (!el) return null;
      const host = el.getBoundingClientRect();
      const r1 = (v) => Math.round(v * 10) / 10;
      return [...el.querySelectorAll(selector)].map((n) => {
        const b = n.getBoundingClientRect();
        const cs = getComputedStyle(n);
        return {
          cls: String(n.getAttribute('class') ?? '').split(/\s+/).filter((c) => c && !c.startsWith('s-')).join(' '),
          text: (n.childElementCount === 0 ? (n.textContent ?? '').trim() : ''),
          x: r1(b.x - host.x), y: r1(b.y - host.y), w: r1(b.width), h: r1(b.height),
          bg: cs.backgroundColor, colour: cs.color, opacity: cs.opacity, visibility: cs.visibility,
          font: r1(parseFloat(cs.fontSize) || 0), shadow: cs.boxShadow,
        };
      });
    }, { id, selector });
  }

  /** Every glyph the control draws, in document order. */
  async texts(id) {
    return (await this.geo(id) ?? []).filter((n) => n.tag === 'text').map((n) => n.text);
  }

  /** Shapes of one tag, optionally filtered, so a check can say "the fourth bar". */
  async shapes(id, tag, where = () => true) {
    return (await this.geo(id) ?? []).filter((n) => n.tag === tag && where(n));
  }

  /**
   * The RASTERISED colour at a fraction of the control's box, as [r,g,b,a].
   * The SVG is serialised and drawn into a canvas, so what comes back is what a pixel would be —
   * gradients, opacity stacking and overlap included, none of which an attribute read can see.
   */
  pixel(id, fx, fy) {
    return this.page.evaluate(async ({ id, fx, fy }) => {
      const el = document.querySelector(`[data-control-id="${id}"]`);
      const svg = el?.querySelector('svg');
      if (!svg) return null;
      const box = svg.getBoundingClientRect();
      const w = Math.max(1, Math.round(box.width));
      const h = Math.max(1, Math.round(box.height));
      const clone = svg.cloneNode(true);
      clone.setAttribute('width', String(w));
      clone.setAttribute('height', String(h));
      const markup = new XMLSerializer().serializeToString(clone);
      const url = 'data:image/svg+xml;charset=utf-8,' + encodeURIComponent(markup);
      const img = new Image();
      await new Promise((resolve, reject) => {
        img.onload = resolve; img.onerror = () => reject(new Error('svg did not rasterise'));
        img.src = url;
      });
      const canvas = document.createElement('canvas');
      canvas.width = w; canvas.height = h;
      const ctx = canvas.getContext('2d');
      ctx.drawImage(img, 0, 0, w, h);
      const px = ctx.getImageData(
        Math.min(w - 1, Math.max(0, Math.round(w * fx))),
        Math.min(h - 1, Math.max(0, Math.round(h * fy))), 1, 1).data;
      return [px[0], px[1], px[2], px[3]];
    }, { id, fx, fy });
  }

  /**
   * The control as the BROWSER ACTUALLY PAINTED IT, sampled at fractions of its box.
   *
   * `pixel()` rasterises a serialised copy of the svg, which is the right tool for an svg renderer
   * and the wrong one for anything drawn with CSS — a background-size, a background-position, a
   * filter or a blend mode is applied by the compositor and never appears in the markup. This takes
   * a real screenshot of the element and decodes it in the page (Image → canvas → getImageData),
   * so what comes back is the compositor's own output.
   */
  async livePixels(id, points) {
    const handle = await this.page.$(`[data-control-id="${id}"]`);
    if (!handle) return null;
    const shot = await handle.screenshot({ type: 'png' });
    const dataUrl = `data:image/png;base64,${shot.toString('base64')}`;
    return this.page.evaluate(async ({ dataUrl, points }) => {
      const img = new Image();
      await new Promise((res, rej) => { img.onload = res; img.onerror = () => rej(new Error('shot did not decode')); img.src = dataUrl; });
      const cv = document.createElement('canvas');
      cv.width = img.width; cv.height = img.height;
      const cx = cv.getContext('2d');
      cx.clearRect(0, 0, cv.width, cv.height);
      cx.drawImage(img, 0, 0);
      return points.map(([fx, fy]) => {
        const d = cx.getImageData(
          Math.min(cv.width - 1, Math.round(cv.width * fx)),
          Math.min(cv.height - 1, Math.round(cv.height * fy)), 1, 1).data;
        return [d[0], d[1], d[2], d[3]];
      });
    }, { dataUrl, points });
  }

  /** The fan-out values this control currently offers a device parameter. */
  ports(id) {
    return this.page.evaluate(async ({ id }) => {
      const { controlPortValues } = await window.__ceImport('/src/CE_Application/utils/controlPortValues.js');
      const { panels } = await window.__ceImport('/src/CE_Application/stores/panels.js');
      const get = (s) => { let v; s.subscribe((x) => { v = x; })(); return v; };
      const flat = (cs, out = []) => { for (const c of cs ?? []) { out.push(c);
        const kids = c?._children?.Children?._children; if (kids) flat(Object.values(kids), out); } return out; };
      // THE ACTIVE PANEL FIRST. Reopening a saved panel keeps every control id, so two open panels
      // hold controls with the SAME id — and a search across all panels returns the one that is not
      // on screen. Reading the old copy while dragging the new one reports a working control as
      // broken, which is exactly what it did before this line existed.
      const { activePanelId } = await window.__ceImport('/src/CE_Application/stores/panels.js');
      const live = get(panels).find((p) => p.id === get(activePanelId));
      const pool = live ? flat(live.controls ?? []) : [];
      const c = pool.find((x) => x._children.Core.id === id)
        ?? flat(get(panels).flatMap((p) => p.controls ?? [])).find((x) => x._children.Core.id === id);
      return c ? controlPortValues(c) : null;
    }, { id });
  }

  session(id) {
    return this.page.evaluate(async (id) => {
      const { panelPreviewSessions } = await window.__ceImport('/src/CE_Application/stores/interactionPreview.js');
      const get = (s) => { let v; s.subscribe((x) => { v = x; })(); return v; };
      return get(panelPreviewSessions)?.[id] ?? null;
    }, id);
  }

  notes() { return this.page.evaluate(() => window.__notes.slice()); }
  forget() { return this.page.evaluate(() => { window.__notes.length = 0; }); }

  /**
   * THE OUTBOUND MIDI BOUNDARY, which is a wider door than the note funnel.
   *
   * `notes()` taps `sendNoteBytes`, and `noteOutputFromBytes` publishes note-on and note-off and
   * nothing else — so a Panic button's CC 120/123/121, a Transport's clock, a Setlist's program
   * change and a Zone Splitter's controller forwarding all pass through that funnel INVISIBLY. The
   * door they do all go through is `triggerRawMidiAction`, which hands bytes to the program.
   * In a browser there is no backend and the call returns early, so one is stood in here and keeps
   * what it is handed. The same stub `browser-checks/midi.entry.js` has always used.
   *
   * Two conditions have to hold or the door never opens, and both are the product's rules rather
   * than the harness's: the program has to look available, and the panel has to name EXACTLY ONE device
   * role — `resolveClockDevice` refuses to guess between two, and sends nothing at all if it
   * cannot tell. So a plain Slider carrying one binding is inserted to name the role, which is
   * also the honest setup: a panel that names no device has nowhere to send.
   *
   * Returns the helper control's id so a check can move it out of the way if it needs to.
   */
  async wire(role = 'mainSynth') {
    const helper = await this.make('Slider', { 'Transform.x': 2, 'Transform.y': 2,
      'Transform.width': 10, 'Transform.height': 10,
      'DeviceBindings.bindings': [{ id: 'wire0', deviceRole: role, parameterId: '', portId: '' }] });
    await this.page.evaluate(() => {
      window.__midiOut = [];
      window.__conspire__ = {
        backend: {
          emitEvent(name, payload) { if (name === 'triggerRawMidiAction') window.__midiOut.push(payload); },
          addEventListener() { return 0; },
          removeEventListener() {},
        },
      };
    });
    await this.settle(200);
    return helper;
  }

  /**
   * Everything the panel has put on the wire, decoded.
   *
   * THE SEPARATORS COME OUT FIRST. The two senders spell a message differently — the transport's own
   * `hex()` joins with nothing ("F21F00") while `bytesToHex` puts spaces between the bytes
   * ("B0 78 00") — and a reader that walks two characters at a time across the second one gets
   * [176, 7, 8, 0], because `parseInt(" 7", 16)` is 7. That reads a panic's CC 120 as CC 7 and looks
   * like the product sending the wrong controller. `raw` keeps whatever was actually handed over.
   */
  sent() {
    return this.page.evaluate(() => (window.__midiOut ?? []).map((m) => {
      const raw = String(m?.message ?? '');
      const hex = raw.replace(/[^0-9a-fA-F]/g, '').toUpperCase();
      const b = [];
      for (let i = 0; i + 1 < hex.length; i += 2) b.push(parseInt(hex.slice(i, i + 2), 16));
      const status = b[0] & 0xF0;
      return { hex, raw, actionId: String(m?.actionId ?? ''), role: String(m?.deviceRole ?? ''),
        status, channel: (b[0] & 0x0F) + 1, data1: b[1], data2: b[2], bytes: b };
    }));
  }

  forgetSent() { return this.page.evaluate(() => { if (window.__midiOut) window.__midiOut.length = 0; }); }

  /**
   * From now, note when the page last sees a hand: a pointer pressed, moved or let go, or a key. A Demo
   * waits a while after the hand before it moves again, and that wait is timed from here, as the page
   * saw it: timed from when the sampling after it began, a busy page that began late saw the Demo come
   * back inside the wait (the wheel's check, CI, 2026-12-17). Read with `lastHand()`.
   */
  armHand() {
    return this.page.evaluate(() => {
      window.__lastHand = null;
      if (window.__handNoted) return;
      window.__handNoted = true;
      for (const type of ['pointerdown', 'pointermove', 'pointerup', 'keydown', 'keyup']) {
        document.addEventListener(type, () => { window.__lastHand = performance.now(); }, true);
      }
    });
  }

  /** When the page last saw a hand since `armHand()`, on the page's own clock (performance.now). */
  async lastHand() {
    const at = await this.page.evaluate(() => window.__lastHand);
    if (typeof at !== 'number') throw new Error('lastHand(): the page saw no hand since armHand()');
    return at;
  }

  /** Take the backend away again. `reopen()` reloads the page, which removes it anyway; this is for
   *  checks that carry on afterwards and should not be running against a half-real bridge. */
  async unwire() {
    await this.page.evaluate(() => { delete window.__conspire__; window.__midiOut = []; });
    await this.settle(120);
  }

  box(id) {
    return this.page.evaluate((id) => {
      const el = document.querySelector(`[data-control-id="${id}"]`);
      if (!el) return null;
      const r = el.getBoundingClientRect();
      return { x: r.x, y: r.y, w: r.width, h: r.height };
    }, id);
  }

  /** The centre of the nth element matching a selector inside the control, in page coordinates. */
  spot(id, selector, index = 0, fy = 0.5) {
    return this.page.evaluate(({ id, selector, index, fy }) => {
      const el = document.querySelector(`[data-control-id="${id}"]`);
      const h = el?.querySelectorAll(selector)?.[index];
      if (!h) return null;
      const r = h.getBoundingClientRect();
      return { x: r.x + r.width / 2, y: r.y + r.height * fy };
    }, { id, selector, index, fy });
  }

  /** A press-and-release at a point, with the settle a drag needs between down and move. */
  async drag(from, to) {
    await this.page.mouse.move(from.x, from.y);
    await this.page.mouse.down();
    await this.settle();
    if (to) await this.page.mouse.move(to.x, to.y, { steps: 8 });
    await this.page.mouse.up();
    await this.settle();
  }

  async click(at) {
    await this.page.mouse.move(at.x, at.y);
    await this.page.mouse.down();
    await this.settle(40);
    await this.page.mouse.up();
    await this.settle();
  }

  /**
   * SAVE AND REOPEN, for real — including a fresh runtime.
   *
   * The panel is serialised to the on-disk `.conspire` format, the PAGE IS RELOADED, and the
   * serialised document is imported into the new runtime. Returns the reopened control's id, so the
   * same behavioural assertion can run again against a renderer that has never seen the original.
   *
   * The reload is the point, and it was added after a review caught the earlier version short.
   * Reopening preserves every control id, and the preview sessions are keyed by control id — so
   * simply adding the deserialised panel handed the new copy the LIVE state of the one it was saved
   * from. An assertion could then pass on a value the file never carried: a component "remembering"
   * its last tab, a pad still latched, a Turing ring still churning. Worse, the module-level state
   * the surface keeps outside any store — held drum pads, the kinetic physics map, the ribbon's
   * current press, the run tickers — survived too. A reload clears all of it at once, which no
   * amount of resetting sessions by id would have done.
   *
   * `localStorage` is cleared first so an autosaved session cannot restore the panel behind us and
   * reintroduce the very id collision this is here to avoid.
   */
  async reopen(id) {
    const payload = await this.page.evaluate(async ({ id }) => {
      const { serializePanel } = await window.__ceImport('/src/CE_Application/stores/panelModel.js');
      const { panels, activePanelId } = await window.__ceImport('/src/CE_Application/stores/panels.js');
      const get = (s) => { let v; s.subscribe((x) => { v = x; })(); return v; };
      const flat = (cs, out = []) => { for (const c of cs ?? []) { out.push(c);
        const kids = c?._children?.Children?._children; if (kids) flat(Object.values(kids), out); } return out; };
      const list = get(panels);
      const panel = list.find((p) => p.id === get(activePanelId)) ?? list[list.length - 1];
      const index = flat(panel.controls ?? []).findIndex((c) => c._children.Core.id === id);
      if (index < 0) return null;
      const json = serializePanel(panel);
      return { index, json: typeof json === 'string' ? json : JSON.stringify(json) };
    }, { id });
    if (!payload) throw new Error('reopen: the control is not on the active panel');

    const wasPreview = await this.page.evaluate(async () => {
      const { previewModeEnabled } = await window.__ceImport('/src/CE_Application/stores/interactionPreview.js');
      let v; previewModeEnabled.subscribe((x) => { v = x; })();
      return v === true;
    });

    await this.page.evaluate(() => { try { localStorage.clear(); } catch { /* private mode */ } });
    await this.page.reload({ waitUntil: 'networkidle' });
    await this.page.waitForSelector('.app', { timeout: 60000 });
    await this.settle(200);
    // The note tap lives on `window`, so it goes with the old page and has to be put back.
    await this.page.evaluate(async () => {
      const { noteOutputEvents } = await window.__ceImport('/src/CE_Application/stores/noteOutput.js');
      window.__notes = [];
      noteOutputEvents.subscribe((v) => { for (const e of v.events ?? []) window.__notes.push({ ...e, at: performance.now() }); });
    });

    const newId = await this.page.evaluate(async ({ payload }) => {
      const { deserializePanel } = await window.__ceImport('/src/CE_Application/stores/panelModel.js');
      const { panels, addPanel } = await window.__ceImport('/src/CE_Application/stores/panels.js');
      const get = (s) => { let v; s.subscribe((x) => { v = x; })(); return v; };
      const flat = (cs, out = []) => { for (const c of cs ?? []) { out.push(c);
        const kids = c?._children?.Children?._children; if (kids) flat(Object.values(kids), out); } return out; };
      addPanel(deserializePanel(payload.json, '', 'reopened'));
      const now = get(panels);
      const opened = now[now.length - 1];
      const again = flat(opened.controls ?? [])[payload.index];
      return again ? again._children.Core.id : '';
    }, { payload });
    if (!newId) throw new Error('reopen: the control did not come back');
    if (wasPreview) await this.preview(true);
    await this.settle(300);
    return newId;
  }
}

/** Round every number in a geometry list, so a sub-pixel layout wobble is not a failure. */
export function rounded(shapes, places = 1) {
  const f = 10 ** places;
  return (shapes ?? []).map((s) => {
    const out = {};
    for (const [k, v] of Object.entries(s)) out[k] = typeof v === 'number' ? Math.round(v * f) / f : v;
    return out;
  });
}

/**
 * The per-property ledger, written BY THE RUN rather than by hand.
 *
 * A hand-written coverage table is a claim; this one is a transcript. Every row carries the
 * property, what its declaration promises, the expectation that was asserted and the value actually
 * measured — so a row cannot say "verified" unless an assertion ran and passed, and an unsupported
 * property has to be recorded as such out loud.
 */
export class Ledger {
  constructor(title) { this.title = title; this.rows = []; this.failures = []; }

  /** A property whose promised effect was asserted and held. */
  ok(type, property, promise, expected, measured) {
    this.rows.push({ type, property, promise, expected, measured, status: 'verified' });
    return true;
  }

  /** A property with no reader anywhere: declared, and inert. Never counted as verified. */
  inert(type, property, promise, note) {
    this.rows.push({ type, property, promise, expected: '—', measured: note, status: 'inert' });
  }

  /** Honest gap: this pass has not observed it, and the row says why. */
  unverified(type, property, promise, why) {
    this.rows.push({ type, property, promise, expected: '—', measured: why, status: 'unverified' });
  }

  /**
   * A catalogued property that TURNS OUT NOT TO EXIST.
   *
   * Distinct from `inert`, which is a real declared field nothing reads. This is a row that was
   * catalogued by assuming a family-wide convention applied to a component that never declared it —
   * so there is no field, no default, no editor row and no verb. Recorded rather than deleted,
   * because a silently vanishing row looks like coverage that was dropped, and the next person to
   * read the component's properties will make the same assumption unless the answer is written
   * down. Nothing here is a defect: a property that was never promised cannot be broken.
   */
  unsupported(type, property, promise, why) {
    this.rows.push({ type, property, promise, expected: '—', measured: why, status: 'not a property' });
  }

  /**
   * A property this suite does not measure because ANOTHER suite does.
   *
   * Distinct from `unverified`, and the distinction was worth adding a status for: a row saying
   * "nothing here can observe it" next to a row in the next file that observes it is not a gap, it
   * is a stale statement, and a reader has no way to tell the two apart. `where` names the suite
   * holding the evidence, so the claim can be followed rather than taken.
   */
  closed(type, property, promise, where) {
    this.rows.push({ type, property, promise, expected: '—', measured: where, status: 'closed elsewhere' });
  }

  /** A reproducible defect. */
  bug(type, property, promise, expected, measured, id) {
    this.rows.push({ type, property, promise, expected, measured, status: `BUG ${id}` });
    this.failures.push(`${id} — ${type}.${property}: expected ${expected}, measured ${measured}`);
  }

  count(status) { return this.rows.filter((r) => r.status === status).length; }

  /** Assert-and-record in one move: the row cannot exist without the assertion having run. */
  check(type, property, promise, expected, measured, compare = (a, b) => JSON.stringify(a) === JSON.stringify(b)) {
    if (compare(expected, measured)) return this.ok(type, property, promise, expected, measured);
    if (process.env.CE_KIT_CONTINUE) {
      this.rows.push({ type, property, promise, expected, measured, status: 'FAILED' });
      this.failures.push(`${type}.${property}: expected ${JSON.stringify(expected)}, measured ${JSON.stringify(measured)}`);
      console.log(`FAILED ${this.failures.at(-1)}`);
      return false;
    }
    const error = new Error(`${type}.${property} — ${promise}\n  expected: ${JSON.stringify(expected)}\n  measured: ${JSON.stringify(measured)}`);
    error.ledgerRow = { type, property, expected, measured };
    throw error;
  }

  markdown() {
    const esc = (v) => String(typeof v === 'string' ? v : JSON.stringify(v))
      .replace(/\|/g, '\\|').replace(/\n/g, ' ').slice(0, 120);
    const lines = [`| Property | Promised effect | Expected | Measured | Status |`, `| --- | --- | --- | --- | --- |`];
    let type = '';
    for (const r of this.rows) {
      if (r.type !== type) { type = r.type; lines.push(`| **${type}** | | | | |`); }
      lines.push(`| \`${r.property}\` | ${esc(r.promise)} | ${esc(r.expected)} | ${esc(r.measured)} | ${r.status} |`);
    }
    return lines.join('\n');
  }

  report() {
    const v = this.count('verified');
    const i = this.count('inert');
    const u = this.count('unverified');
    const c = this.count('closed elsewhere');
    const n = this.count('not a property');
    const closed = c ? `, ${c} closed elsewhere` : '';
    const none = n ? `, ${n} not a property` : '';
    console.log(`\n${this.title}: ${v} verified, ${i} inert, ${u} unverified${closed}${none}, ${this.failures.length} defects, of ${this.rows.length} rows`);
    for (const f of this.failures) console.log(`   ${f}`);
  }
}
