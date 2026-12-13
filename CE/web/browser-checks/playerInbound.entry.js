/**
 * The Player following the instrument, in a real browser.
 *
 * Everything about the inbound index is unit-tested against the profile, but the wiring is not: an
 * $effect that builds the index from the profile source the Player fetches, and two message
 * handlers that hand a decoded value to the preview session. That glue only runs in a browser, with
 * a bridge, against a mounted panel — so nothing in `npm test` touches it. This does.
 *
 * The REAL profile, with all 793 parameters, because the point of the index is coverage. Not the
 * real generated GAIA panel, though: that file is 45MB, and bundling it made Vite chew a gigabyte
 * and never finish. What the panel has to supply is three bindings, and which parameters they name
 * is what carries the argument — a four-nibble one the old map had no address for, a three-nibble
 * one, and a u7 that also arrives as a CC.
 *
 * The bridge is faked only as far as the Player uses it — addEventListener returns a token,
 * removeEventListener takes one, emitEvent is recorded so the RQ1 read-back can be inspected.
 */
import { mount } from 'svelte';
import { get } from 'svelte/store';
import Player from '../src/Player.svelte';
import { createControl } from '../src/CE_Application/models/componentTypes.js';
import { profileSources } from '../src/CE_Application/stores/deviceProfileStores.js';
import { panelPreviewSessions } from '../src/CE_Application/stores/interactionPreview.js';
import { scriptTrace } from '../src/CE_Application/stores/scriptConsole.js';
import gaiaProfile from '../../profiles/test/roland-gaia-sh01.ceditor-device.json';

const listeners = new Map();
const sent = [];
let nextToken = 1;

window.__JUCE__ = {
  backend: {
    emitEvent(name, payload) { sent.push({ name, payload }); },
    addEventListener(name, fn) {
      if (!listeners.has(name)) listeners.set(name, new Map());
      const token = nextToken++;
      listeners.get(name).set(token, fn);
      return token;
    },
    removeEventListener(token) {
      for (const map of listeners.values()) map.delete(token);
    },
  },
};

const fire = (name, payload) => {
  for (const fn of [...(listeners.get(name)?.values() ?? [])]) fn(payload);
};

// Bindings in the shape the generated GAIA panel writes them, scoped parameter ids and all.
function knob(id, parameterId, y) {
  const control = createControl('Knob', { Core: { id, name: id }, Transform: { x: 20, y, width: 60, height: 60 } });
  control._children.DeviceBindings = {
    bindings: [{
      kind: 'deviceParameter', port: 'value', deviceRole: 'Roland GAIA SH-01', parameterId,
      dryRun: false, feedback: { receiveUpdates: true, ignoreOwnEchoes: true, echoWindowMs: 250 },
    }],
  };
  return control;
}

// A raw MIDI binding: no profile parameter, matched by message. Channel pressure specifically,
// because the bridge labels it "midi" rather than "cc" — the Player used to drop everything that
// was not labelled "cc", which would have made these binding kinds dead on arrival.
function pressureKnob(id, y) {
  const control = createControl('Knob', { Core: { id, name: id }, Transform: { x: 120, y, width: 60, height: 60 } });
  control._children.DeviceBindings = {
    bindings: [{
      kind: 'midiControl', port: 'value', deviceRole: 'Roland GAIA SH-01',
      message: 'aftertouch', channel: 0, dryRun: true, feedback: { receiveUpdates: true },
    }],
  };
  return control;
}

// A 14-bit NRPN binding, the only kind whose inbound side needs the assembler: the four CCs arrive
// as four separate bridge callbacks, so the state has to survive between them.
function nrpnKnob(id, y) {
  const control = createControl('Knob', { Core: { id, name: id }, Transform: { x: 220, y, width: 60, height: 60 } });
  control._children.DeviceBindings = {
    bindings: [{
      kind: 'midiControl', port: 'value', deviceRole: 'Roland GAIA SH-01',
      message: 'nrpn', parameterMsb: 1, parameterLsb: 32, valueResolution: 14,
      channel: 0, dryRun: true, feedback: { receiveUpdates: true },
    }],
  };
  return control;
}

// An RPN 0:0 — pitch bend range — bound 7-bit, because for that parameter the Data Entry MSB is
// semitones and the LSB is cents. Its selector CCs are 101/100, so it shares the Data Entry bytes
// with the NRPN knob above: only one of the two can be selected at a time, which is the property
// this check exists to exercise.
function rpnKnob(id, y) {
  const control = createControl('Knob', { Core: { id, name: id }, Transform: { x: 320, y, width: 60, height: 60 } });
  control._children.DeviceBindings = {
    bindings: [{
      kind: 'midiControl', port: 'value', deviceRole: 'Roland GAIA SH-01',
      message: 'rpn', parameterMsb: 0, parameterLsb: 0, valueResolution: 7,
      channel: 0, dryRun: true, feedback: { receiveUpdates: true },
    }],
  };
  return control;
}

const panelDocument = {
  name: 'inbound check',
  width: 400,
  height: 300,
  controls: [
    knob('distortion1', 'distortion.parameter1', 20),   // 4 nibbles, 10 00 04 01
    knob('tempo', 'common.patchTempo', 100),            // 3 nibbles, 10 00 00 0D
    knob('cutoff', 'tone1.filter.cutoff', 180),         // u7, 10 00 01 0C, also CC 102
    pressureKnob('pressure', 20),
    nrpnKnob('nrpn', 100),
    rpnKnob('rpn', 180),
  ],
};

// The same panel with a screen whose field is edited on the screen itself (playerHostKeys.mjs):
// a click puts the caret in it, and the keys type into it without any text box on the page.
const panelWithScreen = {
  ...panelDocument,
  controls: [
    ...panelDocument.controls,
    createControl('LcdDisplay', {
      Core: { id: 'screen', name: 'screen' },
      Transform: { x: 120, y: 250, width: 256, height: 40 },
      Display: {
        cols: 16, rows: 1, editText: 'AB', editCharset: 'upper', editMaxLength: 12, cursorMode: 'off',
        layouts: [{ id: 'home', zones: [{ id: 'edit', show: 'edit', sourceId: '@edit', prefix: '[', suffix: ']', row: 1, colStart: 1, colEnd: 16 }] }],
      },
    }),
  ],
};

// The same panel with a Keyboard and scripts that use ce.keys (playerKeys.mjs): shortcuts, the piano
// through the Keyboard, and keyDown keeping Q.
const keysScript = (id, event, source) => ({ id, name: id, event, source, language: 'javascript', scope: 'panel', target: '*', enabled: true });
const panelWithKeys = {
  ...panelDocument,
  height: 420,
  controls: [
    ...panelDocument.controls,
    createControl('Keyboard', { Core: { id: 'Keys', name: 'Keys' }, Transform: { x: 20, y: 300, width: 360, height: 90 } }),
  ],
  scripts: [
    keysScript('keys-ready', 'onPanelReady', [
      'function onPanelReady() {',
      '  ce.keys.shortcut("Ctrl+G", function (k) { log("SHORTCUT " + k.key + " " + (k.control || "-")); }, { description: "g" });',
      '  ce.keys.shortcut("Up", function () { log("UP"); });',
      '  log("PIANO " + ce.keys.piano({ target: "Keys" }));',
      '}',
    ].join('\n')),
    keysScript('keys-down', 'onKeyDown', 'function onKeyDown(k) { log("KEYDOWN " + k.key + (k.repeat ? " repeat" : "")); return k.key === "Q"; }'),
    keysScript('keys-up', 'onKeyUp', 'function onKeyUp(k) { log("KEYUP " + k.key); }'),
  ],
};

// The same panel with scripts that use ce.ui.menu (playerMenu.mjs): a right-click on any control
// opens a menu at the pointer, and Ctrl+M drops one down under the tempo knob.
const panelWithMenu = {
  ...panelDocument,
  scripts: [
    keysScript('menu-context', 'onContextMenu', [
      'function onContextMenu(mouse) {',
      '  log("CONTEXT " + mouse.x + "," + mouse.y + " " + (mouse.keyboard ? "key" : "mouse"));',
      '  var opened = ce.ui.menu({ title: "Knob", items: [',
      '    "Reset",',
      '    { id: "lock", label: "Locked", checked: true, hint: "L" },',
      '    { separator: true },',
      '    { id: "curve", label: "Response", items: [{ id: "lin", label: "Linear" }, { id: "exp", label: "Exponential" }] },',
      '    { id: "gone", label: "Remove", enabled: false, kind: "danger" },',
      '  ] }, function (pick) { log("PICK " + (pick ? pick.id + " " + pick.path.join("/") : "none")); });',
      '  log("OPENED " + opened);',
      '}',
    ].join('\n')),
    keysScript('menu-ready', 'onPanelReady', [
      'function onPanelReady() {',
      '  ce.keys.shortcut("Ctrl+M", function () {',
      '    ce.ui.menu({ at: "tempo", items: ["Alpha", "Beta", "Gamma"] }, function (pick) { log("DROP " + (pick ? pick.label : "none")); });',
      '  });',
      '  log("MENU READY");',
      '}',
    ].join('\n')),
  ],
};

// A panel whose menus are authored, not scripted (playerMenu.mjs): the cutoff knob has a context
// menu of its own, two buttons are menu buttons, and the panel has a menu for its background.
const menuRow = (fields) => ({ hint: '', icon: '', iconName: '', action: 'none', target: '', value: '', run: '', enabled: true, danger: false, parent: '', ...fields });
function withOwnMenus(scripts) {
  const controls = panelDocument.controls.map((control) => JSON.parse(JSON.stringify(control)));
  const cutoff = controls.find((control) => control._children.Core.id === 'cutoff');
  cutoff._children.Core.menu = {
    opens: 'right-click', title: 'Cutoff', width: 0, reset: true,
    rows: [
      menuRow({ id: 'low', label: 'Low', action: 'setValue', value: '10' }),
      menuRow({ id: 'high', label: 'High', action: 'setValue', value: '100', hint: 'H' }),
      { id: 'sep1', separator: true, parent: '' },
      menuRow({ id: 'other', label: 'Other knobs' }),
      menuRow({ id: 'tempoUp', label: 'Tempo to 90', action: 'setValue', target: 'tempo', value: '90', parent: 'other' }),
      menuRow({ id: 'shout', label: 'Shout', action: 'script', run: 'shout', parent: 'other' }),
      menuRow({ id: 'mine', label: 'Script row' }),
      menuRow({ id: 'learn', label: 'MIDI learn', action: 'learn' }),
    ],
  };
  const button = (id, x, rows, density = 'normal', opens = 'click', y = 20, accent = '') => createControl('MomentaryButton', {
    Core: { id, name: id, menu: { opens, title: '', width: 0, density, accent, reset: false, rows } },
    Transform: { x, y, width: 70, height: 26 },
  });
  return {
    ...panelDocument,
    menu: { opens: 'right-click', title: '', width: 0, reset: false, rows: [menuRow({ id: 'about', label: 'About this panel' })] },
    icons: [
      { id: 'ic-new', name: 'New', isVector: true, dataUrl: `data:image/svg+xml;utf8,${encodeURIComponent('<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 24 24" fill="none" stroke="black" stroke-width="2"><path d="M6 2h9l5 5v15H6z"/><path d="M12 11v6M9 14h6"/></svg>')}` },
      { id: 'ic-dial', name: 'Dial', isVector: true, dataUrl: `data:image/svg+xml;utf8,${encodeURIComponent('<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 24 24" fill="none" stroke="black" stroke-width="2"><circle cx="12" cy="12" r="9"/><path d="M12 12l4-5"/></svg>')}` },
    ],
    controls: [
      ...controls,
      // New has an icon by its id, Cutoff low by its name; the panel carries both (panel.icons).
      button('File', 220, [menuRow({ id: 'new', label: 'New', icon: 'ic-new', iconName: 'New' }), menuRow({ id: 'low', label: 'Cutoff low', iconName: 'Dial', action: 'setValue', target: 'cutoff', value: '10' })]),
      button('Edit', 295, [menuRow({ id: 'undo', label: 'Undo' })], 'roomy'),
      // On a line of their own, so they are no part of the bar above: one opens on a press, one on hover.
      button('Press', 40, [menuRow({ id: 'p1', label: 'Tempo to 70', action: 'setValue', target: 'tempo', value: '70' }), menuRow({ id: 'p2', label: 'Tempo to 80', action: 'setValue', target: 'tempo', value: '80' })], 'normal', 'press', 250, 'FFE0A030'),
      button('Hover', 140, [menuRow({ id: 'h1', label: 'Hovered' })], 'normal', 'hover', 250),
    ],
    scripts,
  };
}
const panelWithOwnMenus = withOwnMenus([]);
const panelWithOwnMenusHeard = withOwnMenus([
  keysScript('own-pick', 'onMenuPick', 'function onMenuPick(info) { log("PICKED " + info.id + " " + info.path.join("/") + " " + info.label); }'),
  keysScript('own-panel-pick', 'onPanelMenuPick', 'function onPanelMenuPick(info) { log("PANEL PICKED " + info.id + " " + info.label); }'),
  // Shift held keeps the right-click: the control's own menu stays shut.
  keysScript('own-context', 'onContextMenu', 'function onContextMenu(mouse) { var keep = (mouse.modifiers & 1) === 1; log("OWN CONTEXT " + keep); return keep; }'),
  keysScript('own-ready', 'onPanelReady', [
    'function onPanelReady() {',
    '  defineAction("shout", function (pick) { log("SHOUT " + pick.id); });',
    '  log("OWN READY");',
    '}',
  ].join('\n')),
]);

// A Menu Bar (playerMenuBar.mjs): one control, four titles. File has a submenu, Edit's rows are a
// script's to answer, Panic is a title with no rows (a plain item) and Locked is greyed.
function withMenuBar(scripts, bar = {}, { barWidth = 320, fileLabel = 'File', lead = false, newLabel = 'New' } = {}) {
  return {
    ...panelDocument,
    width: 520,
    icons: panelWithOwnMenus.icons,
    controls: [
      ...panelDocument.controls.map((control) => JSON.parse(JSON.stringify(control))),
      createControl('MenuBar', {
        Core: { id: 'Bar', name: 'Bar' },
        Transform: { x: 180, y: 20, width: barWidth, height: 26 },
        MenuBar: {
          ...bar,
          rows: [
            ...(lead ? [menuRow({ id: 'go', label: 'Go' })] : []),
            menuRow({ id: 'file', label: fileLabel }),
            menuRow({ id: 'new', label: newLabel, icon: 'ic-new', iconName: 'New', hint: 'Ctrl+N', parent: 'file' }),
            menuRow({ id: 'low', label: 'Cutoff low', action: 'setValue', target: 'cutoff', value: '10', parent: 'file', shortcut: 'Alt+L' }),
            { id: 'sep1', separator: true, parent: 'file' },
            menuRow({ id: 'recent', label: 'Recent', parent: 'file' }),
            menuRow({ id: 'first', label: 'Tempo to 90', action: 'setValue', target: 'tempo', value: '90', parent: 'recent' }),
            menuRow({ id: 'edit', label: 'Edit', shortcut: 'Alt+E' }),
            menuRow({ id: 'sync', label: 'Sync', parent: 'edit', shortcut: 'Alt+S' }),
            menuRow({ id: 'tempoRow', label: 'Set tempo', parent: 'edit' }),
            menuRow({ id: 'panic', label: 'Panic', action: 'script', run: 'panic', shortcut: 'Alt+P' }),
            menuRow({ id: 'locked', label: 'Locked', enabled: false }),
            menuRow({ id: 'never', label: 'Never', parent: 'locked', shortcut: 'Alt+K' }),
          ],
        },
      }),
    ],
    scripts,
  };
}
const barScripts = [
  keysScript('bar-pick', 'onMenuPick', [
    'var sync = false;',
    'function onMenuPick(info) {',
    '  log("BAR " + info.menu + " " + info.id + " " + info.path.join("/") + " " + info.label);',
    '  if (info.id === "sync") {',
    '    sync = !sync;',
    '    ce.ui.menuRow("Bar", "sync", { checked: sync });',
    '    ce.ui.menuRow("bar", "tempoRow", { enabled: !sync, label: sync ? "Tempo follows the host" : "Set tempo", hint: sync ? "sync" : "" });',
    '    ce.ui.menuRow("Bar", "edit", { label: sync ? "Edit*" : "Edit" });',
    '  }',
    '}',
  ].join('\n')),
  keysScript('bar-ready', 'onPanelReady', [
    'function onPanelReady() {',
    '  defineAction("panic", function (pick) { log("PANIC " + pick.id); });',
    '  ce.keys.shortcut("Ctrl+B", function () { log("OPEN " + ce.ui.menuOpen("Bar", "edit")); });',
    '  log("KEYED " + ce.ui.menuRow("Bar", "tempoRow", { shortcut: "alt+t" }));',
    '  ce.ui.menuRow("Bar", "file", { shortcut: "alt+1" });',
    '  log("NO ROW " + ce.ui.menuRow("Bar", "nope", { checked: true }));',
    '  log("NO BAR " + ce.ui.menuRow("Nobody", "sync", { checked: true }));',
    '  log("NO TITLE " + ce.ui.menuOpen("Bar", "nope"));',
    '  log("NO MENU " + ce.ui.menuOpen("tempo"));',
    '  log("BAR READY");',
    '}',
  ].join('\n')),
];
const panelWithBar = withMenuBar(barScripts);
const panelWithBarPress = withMenuBar(barScripts, { opens: 'press', accent: 'FFE0A030', align: 'right', litColour: 'FF7A4A10', bold: true, density: 'roomy' });
// Under a control set (Tolex: cream fields, a red accent), which draws the bar and its menus.
const panelWithBarSet = { ...withMenuBar(barScripts), controlSet: { id: 'tolex' }, controlSets: [] };
// Too narrow for its titles: File fits, and Edit, Panic and Locked are under "»".
const panelWithBarNarrow = withMenuBar(barScripts, {}, { barWidth: 96 });
// Too narrow even for its first title, which is cut short and travels while it is lit.
const panelWithBarCut = withMenuBar(barScripts, {}, { barWidth: 96, fileLabel: 'File and everything else' });
// Three levels under "»" with the panel's edge close: Go fits, File is under "»" with its Recent
// submenu, and one row is longer than a menu may be wide.
const panelWithBarDeep = withMenuBar(barScripts, {}, { barWidth: 70, lead: true, newLabel: 'New from a template with a name that no menu of any reasonable width could hold in full' });
const panelWithBarHover = withMenuBar(barScripts, { opens: 'hover', align: 'center', menuWidth: 240 });
// Its motion (utils/menuBarMotion.js): the line, the flash and the ring play in a plug-in, the Tour never.
const panelWithBarMotion = withMenuBar(barScripts, { indicator: true, titleFlash: true, titleRipple: true, demo: 'tour' });

// What a script says to and asks of the person at the panel (playerUi.mjs): a message, a status
// line and the three questions, each logging its answer.
const panelWithUi = {
  ...panelDocument,
  scripts: [
    keysScript('ui-ready', 'onPanelReady', [
      'function onPanelReady() {',
      '  ce.ui.notify("Patch sent", { duration: 0 });',
      '  ce.ui.status("Connected to GAIA");',
      '  ce.keys.shortcut("Ctrl+M", function () { log("DIALOG " + ce.ui.dialog({ title: "Overwrite patch?", message: "A11 is not empty.", buttons: ["Overwrite", "Cancel"] }, function (a) { log("ANSWER " + a); })); });',
      '  ce.keys.shortcut("Ctrl+K", function () { log("PROMPT " + ce.ui.prompt({ title: "Patch name", value: "Init" }, function (a) { log("NAMED " + a); })); });',
      '  ce.keys.shortcut("Ctrl+L", function () { log("CHOOSE " + ce.ui.choose({ title: "Bank", items: ["A", "B", "C"] }, function (a) { log("CHOSE " + a); })); });',
      '  log("UI READY");',
      '}',
    ].join('\n')),
  ],
};

// What the Player would fetch over the bridge, under the profile id it defaults to.
profileSources.set({
  'roland-gaia': { profileId: 'roland-gaia', source: JSON.stringify(gaiaProfile), native: true },
});

mount(Player, { target: document.getElementById('host') });

// The same panel with a script in each language the player interprets (playerKeys.mjs): the
// sandbox and the C++, C# and Java interpreters are imported when the first script in them runs, not
// with the page, so this is a built page finding each of those files as a script asks for it.
const languageScript = (language, source) => ({ id: `ready-${language}`, name: language, event: 'onPanelReady', source, language, scope: 'panel', target: '*', enabled: true });
const panelWithLanguages = {
  ...panelDocument,
  scripts: [
    languageScript('javascript', 'function onPanelReady() { log("READY javascript"); }'),
    languageScript('cpp', 'void onPanelReady(Ctx ctx, Event e) { ctx.log("READY cpp"); }'),
    languageScript('csharp', 'public static class Panel { public static void OnPanelReady(dynamic ctx, dynamic e) { ctx.Log("READY csharp"); } }'),
    languageScript('java', 'public class Panel { public static void onPanelReady(Ctx ctx, Event e) { ctx.log("READY java"); } }'),
  ],
};

window.__player = {
  load: (variant) => fire('loadPanel', { panel: variant === 'languages' ? panelWithLanguages : variant === 'screen' ? panelWithScreen : variant === 'keys' ? panelWithKeys : variant === 'menu' ? panelWithMenu : variant === 'ui' ? panelWithUi : variant === 'own' ? panelWithOwnMenus : variant === 'ownHeard' ? panelWithOwnMenusHeard : variant === 'bar' ? panelWithBar : variant === 'barPress' ? panelWithBarPress : variant === 'barHover' ? panelWithBarHover : variant === 'barSet' ? panelWithBarSet : variant === 'barNarrow' ? panelWithBarNarrow : variant === 'barCut' ? panelWithBarCut : variant === 'barDeep' ? panelWithBarDeep : variant === 'barMotion' ? panelWithBarMotion : panelDocument }),
  // What the panel's scripts said, and a control's preview session (playerKeys.mjs).
  trace: () => get(scriptTrace).map((t) => t.message),
  session: (controlId) => get(panelPreviewSessions)?.[controlId] ?? null,
  cc: (hex) => fire('midiInputMessage', { messageType: 'cc', hex }),
  // As the bridge labels anything that is not 0xB0: "midi", not "cc".
  channelMidi: (hex) => fire('midiInputMessage', { messageType: 'midi', hex }),
  sysex: (hex) => fire('sysexInputMessage', { hex }),
  value: (controlId) => get(panelPreviewSessions)?.[controlId]?.valueOverride,
  bound: () => Object.keys(get(panelPreviewSessions) ?? {}).length,
  // Every RQ1 the read-back sent, as parameterId -> the byte count the request asks for. The size
  // is the last of the four size bytes, at offset 14 of the message.
  // What the page sent the host under one event name, and a clean slate (playerHostKeys.mjs).
  events: (name) => sent.filter((e) => e.name === name).map((e) => e.payload),
  forget: () => { sent.length = 0; },
  pressed: (controlId) => get(panelPreviewSessions)?.[controlId]?.pressed === true,
  requests: () => Object.fromEntries(sent
    .filter((e) => e.name === 'triggerRawMidiAction' && String(e.payload?.actionId ?? '').startsWith('rq1_'))
    .map((e) => [String(e.payload.actionId).slice(4), parseInt(String(e.payload.message).trim().split(/\s+/)[14], 16)])),
};
