/**
 * Panel animations, played by the real renderers in a real browser.
 *
 * The unit tests pin which transition the tracker picks for each change. What they cannot see is
 * whether that choice reaches the screen: that CanvasControl writes it into the control's style, that
 * a part's painting layers read the colour timing through the inherited custom property, that the
 * slider glide moves the drawn pointer, and that the operating system's reduced-motion setting is
 * honoured. This mounts the preview surface over a small panel and drives its preview sessions.
 */
import '../src/assets/fonts/panelFonts.css';
import { mount } from 'svelte';
import { get } from 'svelte/store';
import GaiaPagesHarness from './GaiaPagesHarness.svelte';
import { panels, addPanel, setActivePanel } from '../src/CE_Application/stores/panels.js';
import { createControl } from '../src/CE_Application/models/componentTypes.js';
import {
  panelPreviewSessions,
  createInteractionPreviewSession,
  setPreviewModeEnabled,
  updatePanelPreviewSession,
} from '../src/CE_Application/stores/interactionPreview.js';
import { animationActivity } from '../src/CE_Application/stores/animationActivity.js';
import { startTransport, stopTransport, setTransportBpm } from '../src/CE_Application/stores/transport.js';
import { scriptApiForTesting } from '../src/CE_Application/scripting/panelRuntime.js';
import { createCustomComponentStarterPatch } from '../src/CE_Application/utils/customComponentFactory.js';
import { setNestedValue } from '../src/CE_Application/stores/controlTreeUtils.js';
import { animationsPatch } from '../src/CE_Application/utils/animationModel.js';
import { nameValueSwapPatch, newTextEffectShape } from '../src/CE_Application/utils/textEffects.js';
import { addPatternPatch } from '../src/CE_Application/utils/patternLayers.js';

window.__conspire__ = undefined;

function place(control, id, x, y, w, h) {
  control._children.Core.id = id;
  control._children.Core.name = id;
  Object.assign(control._children.Transform, { x, y, width: w, height: h });
  return control;
}

const animation = (name, trigger, targets, duration, easing = 'linear') => ({
  _type: 'Animation', name, enabled: true, kind: 'transition', trigger, targets, duration, delay: 0, easing,
});

// A Button whose Hover state patches its fill colour and whose Pressed state patches colour and scale
// — the shipped states — with two animations that differ in timing, the case the audit led with.
const button = place(createControl('Button'), 'btn', 20, 20, 160, 48);
button._children.Animations._children = {
  hoverIn: animation('hoverIn', { type: 'stateChange', from: ['*'], to: ['hover'] },
    [{ path: 'Transform.scale', properties: ['transform'] }, { path: 'Background.Fill.colour', properties: ['colour'] }], 400),
  pressIn: animation('pressIn', { type: 'stateChange', from: ['*'], to: ['pressed'] },
    [{ path: 'Transform.scale', properties: ['transform'] }], 80),
};

// A Knob with its shipped animations: pointerSlide and rangeSlide, on a value change. Slowed to
// 600ms so "mid-glide" is a wide window and not a race with the frame clock.
const knob = place(createControl('Knob'), 'knob', 220, 20, 120, 120);
for (const name of ['pointerSlide', 'rangeSlide']) knob._children.Animations._children[name].duration = 600;

// Two Ranges whose press animation uses the two easings CSS has no name for: a spring, written as
// CSS linear(), and a curve drawn by hand.
const springy = place(createControl('Range'), 'springy', 20, 100, 120, 28);
Object.assign(springy._children.Animations._children.pressIn, { easing: 'spring', spring: { damping: 6, frequency: 12 }, duration: 500 });
const drawn = place(createControl('Range'), 'drawn', 20, 150, 120, 28);
Object.assign(drawn._children.Animations._children.pressIn, { easing: 'custom', bezier: [0.1, 0.7, 0.2, 1.3] });

// Keyframes, the second kind: a slow pulse that never stops, on a control turned 20° by its own
// transform — the pulse has to compose with that, not replace it — and a flash on every beat.
const keyframes = (name, trigger, frames, duration) => ({
  _type: 'Animation', name, enabled: true, kind: 'keyframes', trigger, targets: [{ path: 'Transform' }],
  frames, duration, delay: 0, easing: 'linear',
});
const pulser = place(createControl('Range'), 'pulser', 220, 150, 100, 28);
pulser._children.Transform.rotation = 20;
pulser._children.Animations._children = {
  pulse: keyframes('pulse', { type: 'always' }, [{ at: 0, scale: 1 }, { at: 0.5, scale: 1.5 }, { at: 1, scale: 1 }], 2000),
};
const beater = place(createControl('Range'), 'beater', 340, 150, 50, 28);
beater._children.Animations._children = {
  flash: keyframes('flash', { type: 'beat', every: 1 }, [{ at: 0, opacity: 0.2 }, { at: 1, opacity: 1 }], 200),
  wink: keyframes('wink', { type: 'script' }, [{ at: 0, scale: 1 }, { at: 0.5, scale: 0.6 }, { at: 1, scale: 1 }], 400),
};

// The tab-group starter, as the component library makes it: its states swap which page part is
// visible, and its pageFade animation cross-fades them (phase-5 item K). Built the way
// tools/scripts/qa/sheets/packages.mjs builds a starter, dot paths into the tree.
const tabs = place(createControl('CustomComponent'), 'tabs', 20, 200, 260, 160);
for (const [dotPath, value] of Object.entries(createCustomComponentStarterPatch('starter.tabGroup'))) {
  const parts = dotPath.split('.');
  if (parts.length === 1) { tabs._children[parts[0]] = value; continue; }
  const field = parts.pop();
  let node = tabs._children;
  for (const key of parts) node = node?.[key]?._children ?? node?.[key];
  if (node && typeof node === 'object') node[field] = value;
}
Object.assign(tabs._children.Core, { id: 'tabs', name: 'tabs' });
Object.assign(tabs._children.Transform, { x: 20, y: 200, width: 260, height: 160 });
tabs._children.Animations._children.pageFade.duration = 800;   // slow enough to sample mid-fade

// Colour frames: a button whose fill and label colour pulse, and a status lamp whose lamp part
// pulses while its caption — another part of the same control — must not.
const glow = place(createControl('Button'), 'glow', 290, 205, 100, 40);
glow._children.Animations._children = {
  glowing: keyframes('glowing', { type: 'always' }, [
    { at: 0, fill: 'FF102030', text: 'FFFFFFFF' },
    { at: 0.5, fill: 'FFFF8800', text: 'FF000000' },
    { at: 1, fill: 'FF102030', text: 'FFFFFFFF' },
  ], 2000),
};
const lamp = place(createControl('CustomComponent'), 'lamp', 290, 260, 100, 60);
for (const [dotPath, value] of Object.entries(createCustomComponentStarterPatch('starter.statusLamp'))) {
  const parts = dotPath.split('.');
  if (parts.length === 1) { lamp._children[parts[0]] = value; continue; }
  const field = parts.pop();
  let node = lamp._children;
  for (const key of parts) node = node?.[key]?._children ?? node?.[key];
  if (node && typeof node === 'object') node[field] = value;
}
Object.assign(lamp._children.Core, { id: 'lamp', name: 'lamp' });
Object.assign(lamp._children.Transform, { x: 290, y: 260, width: 100, height: 60 });
lamp._children.Animations._children.throb = {
  ...keyframes('throb', { type: 'always' }, [{ at: 0, fill: 'FF003300' }, { at: 0.5, fill: 'FF00FF66' }, { at: 1, fill: 'FF003300' }], 2000),
  targets: [{ path: 'Parts.lamp' }],
};

// …and a knob whose pointer — drawn as SVG, not as a box — pulses its colour.
const tinted = place(createControl('Knob'), 'tinted', 345, 20, 50, 50);
tinted._children.Animations._children = {
  tint: {
    ...keyframes('tint', { type: 'always' }, [{ at: 0, fill: 'FFFFFFFF' }, { at: 0.5, fill: 'FFFF2200' }, { at: 1, fill: 'FFFFFFFF' }], 2000),
    targets: [{ path: 'Parts.pointerCurrent' }],
  },
};

// The States tab's Events row (2026-11-24): keyframe animations a gesture plays — a click, a long
// press, a flick upwards and a wheel turned up — on one button, so a real mouse can be pointed at it.
const clicker = place(createControl('Button'), 'clicker', 345, 80, 50, 50);
const gesture = (name, trigger, frames) => ({ ...keyframes(name, { type: 'event', ...trigger }, frames, 900), iterations: 1 });
clicker._children.Animations._children = {
  bump: gesture('bump', { event: 'click' }, [{ at: 0, scale: 1 }, { at: 0.5, scale: 0.7 }, { at: 1, scale: 1 }]),
  hold: gesture('hold', { event: 'longPress', hold: 500 }, [{ at: 0, opacity: 1 }, { at: 0.5, opacity: 0.3 }, { at: 1, opacity: 1 }]),
  fling: gesture('fling', { event: 'flick', direction: 'up', speed: 300 }, [{ at: 0, y: 0 }, { at: 0.5, y: -10 }, { at: 1, y: 0 }]),
  spin: gesture('spin', { event: 'wheelUp' }, [{ at: 0, rotate: 0 }, { at: 1, rotate: 90 }]),
};

// The Text engine (step 2, 2026-11-24): a Label whose words a script types in, and the owner's name ↔
// value swap — a Label attached to the knob that shows its name, and its value while it is touched.
const caption = place(createControl('Label'), 'caption', 20, 362, 160, 18);
caption._children.Text.content = 'Typewriter';
for (const [path, value] of Object.entries(animationsPatch(caption, { typeIn: newTextEffectShape('typeIn', 'typewriter', 'in') }))) {
  setNestedValue(caption, path, value);
}
const knobName = place(createControl('Label'), 'knobName', 200, 362, 160, 18);
knobName._children.Core.attachedTo = 'knob';
for (const [path, value] of Object.entries(nameValueSwapPatch(knobName, animationsPatch).patch)) setNestedValue(knobName, path, value);

// Pattern and Paint (step 3, 2026-11-24). A Button whose Hover state turns its gradient and recolours
// a stop, eased over a second; a Label whose gradient spins on a loop; and the owner's "Wave": a sine
// wave in a row behind the words and dots drifting diagonally in front of them.
const CHROME = { type: 'linear', angle: 90, edge: 0, stops: [{ color: 'FF333A40', position: 0 }, { color: 'FFE8EEF3', position: 50 }, { color: 'FF333A40', position: 100 }] };
const chrome = place(createControl('Button'), 'chrome', 20, 400, 160, 40);
Object.assign(chrome._children.Background._children.Fill, { solidEnabled: false, gradientEnabled: true, gradient: CHROME });
chrome._children.States._children.Hover.patches.component = {
  'Background.Fill.gradient': { ...CHROME, angle: 270, stops: [{ color: 'FF333A40', position: 0 }, { color: 'FFFF0000', position: 50 }, { color: 'FF333A40', position: 100 }] },
};
chrome._children.Animations._children = {
  chromeTurn: animation('chromeTurn', { type: 'stateChange', from: ['*'], to: ['hover'] }, [{ path: 'Background.Fill.gradient', properties: ['colour'] }], 1000),
};
const spinner = place(createControl('Label'), 'spinner', 200, 400, 160, 40);
spinner._children.Text.content = 'Spin';
Object.assign(spinner._children.Background._children.Fill, { solidEnabled: false, gradientEnabled: true, gradient: { ...CHROME, type: 'conical' } });
for (const [path, value] of Object.entries(animationsPatch(spinner, {
  spin: { _type: 'Animation', name: 'spin', enabled: true, kind: 'keyframes', duration: 2000, delay: 0, easing: 'linear',
    trigger: { type: 'always' }, targets: [{ path: 'Transform' }], frames: [{ at: 0, turn: 0 }, { at: 1, turn: 360 }] },
}))) setNestedValue(spinner, path, value);
const wave = place(createControl('Label'), 'wave', 380, 400, 200, 60);
wave._children.Text.content = 'Wave';
for (const fields of [
  { src: 'builtin:sine', repeat: 'x', speed: 64, direction: 0, tint: 'FF14B8A6' },
  { src: 'builtin:dots', repeat: 'both', speed: 40, direction: 45, tint: '80FFFFFF', place: 'front' },
]) {
  const { patch } = addPatternPatch(wave._children.Background, 'Background', fields);
  for (const [path, value] of Object.entries(patch)) setNestedValue(wave, path, value);
}

// ce.anim is declared because this panel has no script of its own for the runtime to derive it from;
// a panel whose script calls ce.anim.play gets the module from that script.
const panel = {
  id: 'motion', name: 'Motion', width: 400, height: 380, bgColour: 'FF1E1E1E',
  controls: [button, knob, springy, drawn, pulser, beater, tabs, glow, lamp, tinted, clicker, caption, knobName, chrome, spinner, wave],
  scripting: { modules: ['ce.core', 'ce.anim'] },
};
panels.set([]);
addPanel(panel);
setActivePanel(panel.id);
panelPreviewSessions.set(Object.fromEntries([button, knob, springy, drawn, pulser, beater, tabs, glow, lamp, tinted, clicker, caption, knobName, chrome, spinner, wave].map((c) => [c._children.Core.id, createInteractionPreviewSession(c)])));
mount(GaiaPagesHarness, { target: document.getElementById('host'), props: { panelId: panel.id } });
setPreviewModeEnabled(true);

const root = (id) => document.querySelector(`.canvas-control[data-control-id="${id}"]`);

window.__motion = {
  set: (id, patch) => updatePanelPreviewSession(id, patch),
  session: (id) => get(panelPreviewSessions)[id],
  /** The control's own transition, as the browser computed it. */
  rootTransition: (id) => {
    const style = getComputedStyle(root(id));
    return { property: style.transitionProperty, duration: style.transitionDuration, timing: style.transitionTimingFunction, colourVar: style.getPropertyValue('--ce-colour-transition').trim() };
  },
  /** Every element inside the control that is transitioning a colour, and its computed background. */
  paintLayers: (id) => [...root(id).querySelectorAll('*')]
    .map((el) => ({ el, style: getComputedStyle(el) }))
    .filter(({ style }) => /background-color/.test(style.transitionProperty))
    .map(({ el, style }) => ({ cls: String(el.className?.baseVal ?? el.className), duration: style.transitionDuration, background: style.backgroundColor })),
  /** The plain fill layer of a control: its colour now, and the transition it is running. */
  fill: (id) => {
    const style = getComputedStyle(root(id).querySelector('.control-content'));
    return { background: style.backgroundColor, property: style.transitionProperty, duration: style.transitionDuration };
  },
  /** What the knob draws, as markup — a pointer that moved is markup that changed. */
  knobMarkup: () => root('knob')?.querySelector('svg')?.outerHTML ?? '',
  activity: () => get(animationActivity),
  /** The keyframe animation on a control and where it has the control right now. */
  keyframes: (id) => {
    const style = getComputedStyle(root(id));
    return { name: style.animationName, scale: style.scale, transform: style.transform };
  },
  /** A control's own colour layers: the absorbed fill, the label, and what they are animating. */
  colours: (id) => {
    const content = getComputedStyle(root(id).querySelector('.control-content'));
    const text = root(id).querySelector('.text-span');
    const textStyle = text ? getComputedStyle(text) : null;
    return { fill: content.backgroundColor, fillAnimation: content.animationName, text: textStyle?.color ?? null, textAnimation: textStyle?.animationName ?? null };
  },
  /** Every element of one part that paints a background, its colour, and the paint channel it inherits. */
  partPaint: (id, name) => {
    const el = root(id)?.querySelector(`.interactive-part[data-part-name="${name}"]`);
    if (!el) return null;
    const layers = [el, ...el.querySelectorAll('*')].map((node) => getComputedStyle(node))
      .filter((style) => style.animationName !== 'none')
      .map((style) => ({ animation: style.animationName, background: style.backgroundColor, fill: style.fill, stroke: style.stroke }));
    return { channel: getComputedStyle(el).getPropertyValue('--ce-kf-paint').trim(), layers };
  },
  /** The SVG shapes inside a control that are playing a colour channel, and their paint now. */
  shapePaint: (id) => [...root(id).querySelectorAll('svg *')].map((node) => getComputedStyle(node))
    .filter((style) => /ce-kf-(shape|stroke)-/.test(style.animationName))
    .map((style) => ({ animation: style.animationName, fill: style.fill, stroke: style.stroke })),
  startTransport: (bpm) => { setTransportBpm(bpm); startTransport(0); },
  /** A part of a control as the browser has it: there at all, visible, and how opaque. */
  part: (id, name) => {
    const el = root(id)?.querySelector(`.interactive-part[data-part-name="${name}"]`);
    if (!el) return null;
    const style = getComputedStyle(el);
    return { visibility: style.visibility, opacity: Number(style.opacity), transition: style.transitionProperty };
  },
  /** Switch the tab group's page, the way its own tab buttons set the channel. */
  setTab: (value) => {
    const session = get(panelPreviewSessions).tabs;
    updatePanelPreviewSession('tabs', { customValues: { ...(session?.customValues ?? {}), tab: value } });
  },
  /** A script's ce.anim.play, through the real script API. */
  scriptPlay: (control, name) => scriptApiForTesting('', 'motion-script').animatePlay(control, name),
  stopTransport: () => stopTransport(),
  /** The element of a control that paints its fill gradient, and what the browser computes for it. */
  gradient: (id) => {
    const el = [...(root(id)?.querySelectorAll('.control-content, .bg-fill-layer') ?? [])]
      .find((node) => /gradient\(/.test(getComputedStyle(node).backgroundImage));
    if (!el) return null;
    const style = getComputedStyle(el);
    return { image: style.backgroundImage, angle: style.getPropertyValue('--ce-ga').trim(), turn: style.getPropertyValue('--ce-g-turn').trim(), colour1: style.getPropertyValue('--ce-gc1').trim() };
  },
  /** A control's patterns as drawn: each layer's place, its movers' current offsets, its paint. */
  patterns: (id) => [...(root(id)?.querySelectorAll('.pattern-layer') ?? [])].map((layer) => {
    const paint = layer.querySelector('.pattern-paint');
    const paintStyle = getComputedStyle(paint);
    return {
      name: layer.dataset.pattern,
      place: layer.dataset.place,
      moveX: (() => { const m = layer.querySelector('.pattern-move-x'); return m ? getComputedStyle(m).translate : null; })(),
      moveY: (() => { const m = layer.querySelector('.pattern-move-y'); return m ? getComputedStyle(m).translate : null; })(),
      tint: paintStyle.backgroundColor,
      mask: (paintStyle.maskImage || paintStyle.webkitMaskImage || '').slice(0, 30),
      afterText: !!root(id)?.querySelector('.text-span') && !!(root(id).querySelector('.text-span').compareDocumentPosition(layer) & Node.DOCUMENT_POSITION_FOLLOWING),
    };
  }),
  /** A control's words as drawn: the live pieces and their animations, and the ghost of a swap. */
  words: (id) => {
    const el = root(id);
    if (!el) return null;
    const live = [...el.querySelectorAll('.text-span:not(.text-ghost) .text-glyphs span')].filter((span) => !span.classList.contains('text-line'));
    const ghost = [...el.querySelectorAll('.text-ghost .text-glyphs span')].filter((span) => !span.classList.contains('text-line'));
    const names = (spans) => [...new Set(spans.map((span) => getComputedStyle(span).animationName).filter((name) => name && name !== 'none'))];
    return {
      text: el.querySelector('.text-span:not(.text-ghost) .text-glyphs')?.textContent ?? '',
      pieces: live.length,
      animations: names(live),
      ghostText: el.querySelector('.text-ghost .text-glyphs')?.textContent ?? '',
      ghostAnimations: names(ghost),
    };
  },
};
