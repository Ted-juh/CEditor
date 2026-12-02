// showpiecePanels.js — Showpieces: panels that put every engine of the animation editor to work at
// once, as an instrument would, rather than one at a time. Written to CE/panels/Showpieces/ by
// export-showcases.mjs.
//
//   Reactor     a cold-fusion console. One knob's value drives the whole panel (a scene on a value):
//               three rings counter-rotate faster as the core heats from blue to white-hot, hot rings
//               fade in over the cold ones, CRITICAL comes up past 80%. The panel boots (a scene on
//               open, its last marker calling a script that spins the core up with ce.anim.to, so the
//               value, and with it the scene, moves by itself). Holding IGNITE fills its lamp over the
//               hold and fires: a scene on its Executed state sends shockwaves out and a shudder through
//               every control in the order it reaches them, the title explodes back in, and its markers
//               call the script, which writes the screen and drives the core to the edge and back.
//               SCRAM cools it all down the same way. Two meters follow the core with their own
//               ballistics, the screen reads the core live, the field and the scope run themselves,
//               and every control wears built-in presets: numbers thrown off the core as it turns,
//               detents, odometers, a glow, a lamp, an alarm. A hover pulse that finishes its round,
//               a pop that carries on from where it is, a scene that lets itself finish.
//
//   Night Drive a road at sunset, driven by hand. The journey is a scene whose playhead is a drag on
//               the road: pull it toward you and the dashes, the grid, the posts and the palms come
//               down it in perspective (frames worked out from their depth, a pass at a time, each
//               jumping back to the horizon unseen under the dashboard); flick it and let go and it
//               carries on and slows. Along it the sun sinks behind the hills, night falls, the
//               stars and the moon come out, two shooting stars cross, and the city rises at the end.
//               Its markers come by as it goes, and the script turns how soon each follows the last
//               into a speed on the speedometer (the meter's own ballistics carry the needle) and a
//               distance and a time of day on the trip computer. The pointer across the sky is
//               another scene's playhead (the hills' parallax, on a spring); the LIGHTS switch's
//               value a third's (the headlights catch, flicker and hold); the radio names the
//               station the dial is near (a script watching the knob).
//
// Everything here is the library's presets, frames and effects written out; the drawings are made
// for these panels.

import {
  svg, frames, text, fx, panelMaker, SHOWPIECE_KIND, pattern, gradient, radial, picture, glow, RING, seeded, starTile,
} from './festivalKit.js';
import { COMPONENT_PRESETS } from '../src/CE_Application/stores/animationPresetLibrary.js';
import { applyPresetPatch } from '../src/CE_Application/utils/animationPresetModel.js';
import { setNestedValue } from '../src/CE_Application/stores/controlTreeUtils.js';
import { getControlSet } from '../src/CE_Application/models/controlSets.js';
import { resolveControlForSet } from '../src/CE_Application/models/controlSetFamilies.js';
import { LCD_PALETTES } from '../src/CE_Application/editor/LcdDisplayRenderer.svelte';

const showpiece = (id, name, options = {}) => panelMaker(id, name, { ...options, kind: SHOWPIECE_KIND });

const PRESET_BY_ID = new Map(COMPONENT_PRESETS.flatMap((component) => component.groups.flatMap((group) => group.entries)).map((entry) => [entry.id, entry]));

/**
 * Put built-in presets on a control as the library's Apply does, judged as the panel's set draws it;
 * the panel carries each (`carried`). A preset that will not go on throws, naming why.
 */
function wear(control, ids, carried, setId) {
  for (const id of ids) {
    const entry = PRESET_BY_ID.get(id);
    if (!entry) throw new Error(`no preset ${id}`);
    // Judged by the set the control is drawn in: its own where it has one, else the panel's.
    const drawn = resolveControlForSet(control, getControlSet(control._children.Core.controlSetId || setId));
    const { patch, reason } = applyPresetPatch(control, entry.preset, { drawn });
    if (!patch) throw new Error(`${id} does not fit ${control._children.Core.name}: ${reason}`);
    for (const [path, value] of Object.entries(patch)) setNestedValue(control, path, value);
    carried.set(entry.preset.id, entry.preset);
  }
  return control;
}

/** An animation of the control's own, written into its Animations section. */
function own(control, name, node) {
  control._children.Animations._children[name] = { _type: 'Animation', name, enabled: true, ...node };
  return control;
}

const onPalette = (lcd, id) => {
  const palette = LCD_PALETTES[id];
  Object.assign(lcd._children.Display, { palette: id, litColour: palette.lit, unlitColour: palette.unlit, screenColour: palette.screen, backlightColour: palette.backlight });
};

/** A point on a circle, for drawing: `[x, y]` at `degrees` (0 at the top, clockwise). */
const on = (cx, cy, r, degrees) => {
  const a = ((degrees - 90) * Math.PI) / 180;
  return [cx + r * Math.cos(a), cy + r * Math.sin(a)];
};
const f1 = (n) => Number(n.toFixed(1));
/** An arc's path from `from` to `to` degrees. */
const arc = (cx, cy, r, from, to) => {
  const [x1, y1] = on(cx, cy, r, from);
  const [x2, y2] = on(cx, cy, r, to);
  return `M${f1(x1)} ${f1(y1)} A${r} ${r} 0 ${to - from > 180 ? 1 : 0} 1 ${f1(x2)} ${f1(y2)}`;
};

// --- Reactor ------------------------------------------------------------------------------------

const RW = 1000;
const RH = 640;
const SET = 'edge-light';
// Cold and hot: the same drawings in two inks, the hot laid over the cold and faded in with the core.
const COLD = { line: '#1d6f99', bright: '#3fd2ff', soft: '#2a8fc2' };
const HOT = { line: '#9a3a12', bright: '#ffb347', soft: '#ff6a2a' };

function outerRing({ line, bright }) {
  const c = 180;
  const ticks = [];
  for (let d = 0; d < 360; d += 6) {
    const long = d % 30 === 0;
    const [x1, y1] = on(c, c, long ? 158 : 163, d);
    const [x2, y2] = on(c, c, 170, d);
    ticks.push(`<line x1="${f1(x1)}" y1="${f1(y1)}" x2="${f1(x2)}" y2="${f1(y2)}" stroke="${long ? bright : line}" stroke-width="${long ? 3 : 1.5}"/>`);
  }
  const arcs = [0, 120, 240].map((d) => `<path d="${arc(c, c, 150, d + 8, d + 62)}" fill="none" stroke="${bright}" stroke-width="7" stroke-linecap="round"/>`);
  return svg(`<circle cx="${c}" cy="${c}" r="174" fill="none" stroke="${line}" stroke-width="2"/>${ticks.join('')}${arcs.join('')}`, 360, 360);
}

function middleRing({ line, bright, soft }) {
  const c = 135;
  const arcs = [20, 200].map((d) => `<path d="${arc(c, c, 118, d, d + 140)}" fill="none" stroke="${bright}" stroke-width="10" stroke-linecap="round" opacity="0.85"/>`);
  const dots = [20, 160, 200, 340].map((d) => { const [x, y] = on(c, c, 118, d); return `<circle cx="${f1(x)}" cy="${f1(y)}" r="7" fill="${soft}"/>`; });
  return svg(`<circle cx="${c}" cy="${c}" r="130" fill="none" stroke="${line}" stroke-width="2" stroke-dasharray="4 9"/>${arcs.join('')}${dots.join('')}`, 270, 270);
}

function innerRing({ line, bright }) {
  const c = 95;
  const hex = Array.from({ length: 6 }, (_, i) => on(c, c, 88, i * 60)).map(([x, y]) => `${f1(x)},${f1(y)}`).join(' ');
  const spokes = [30, 150, 270].map((d) => { const [x1, y1] = on(c, c, 58, d); const [x2, y2] = on(c, c, 80, d); return `<line x1="${f1(x1)}" y1="${f1(y1)}" x2="${f1(x2)}" y2="${f1(y2)}" stroke="${bright}" stroke-width="4" stroke-linecap="round"/>`; });
  return svg(`<polygon points="${hex}" fill="none" stroke="${bright}" stroke-width="3"/><circle cx="${c}" cy="${c}" r="66" fill="none" stroke="${line}" stroke-width="2" stroke-dasharray="2 6"/>${spokes.join('')}`, 190, 190);
}

export const REACTOR_SCRIPT = `// Unit 7's operator: what the screen's first line says, and where the core's value goes. The core's
// value drives the Output scene, so moving it with ce.anim.to moves the whole panel.
function say(words) { ce.components.lcd.text('Status', 1, words); }
function spin(to, duration, curve) { ce.anim.to('Core', to, { duration: duration, curve: curve }); }

defineAction('booted', function () { say('UNIT 7   ONLINE'); spin(32, 2600, 'outCubic'); });
defineAction('ignite', function () { say('** IGNITION **'); spin(97, 1700, 'outBack'); });
defineAction('stable', function () { say('CORE   STABLE'); spin(60, 2600, 'inOutCubic'); });
defineAction('scram', function () { say('SCRAM  COOLING'); spin(0, 2800, 'outCubic'); });

// A panel opened from a file runs its scripts once they are trusted, by when the boot's marker has
// passed with nothing to answer it: start the core here too.
say('UNIT 7   ONLINE');
spin(32, 2600, 'outCubic');
`;

function reactor() {
  const f = showpiece('reactor', 'Reactor', { bg: 'FF04070B', width: RW, height: RH, set: SET });
  const carried = new Map();
  const cx = 500;
  const cy = 262;

  // The hull: a cold gradient, a faint grid, scanlines drifting down.
  const hull = gradient(f.label('Hull', '', 0, 0, RW, RH), 180, [[0, '#0a121b'], [100, '#030508']]);
  pattern(hull, { src: 'builtin:grid', tint: 'FF10324A', opacity: 45, repeat: 'both', scale: 2.2, speed: 0 });
  pattern(hull, { src: 'builtin:scanlines', tint: 'FF2AD2FF', opacity: 7, repeat: 'both', speed: 12, direction: 90 });
  // The heat: a red glow under the reactor, at nothing until the core runs hot.
  const heat = radial(f.label('Heat', '', cx - 330, cy - 280, 660, 560), [[0, 'rgba(255,90,30,0.55)'], [45, 'rgba(255,60,20,0.18)'], [100, 'rgba(0,0,0,0)']]);
  heat._children.Transform.opacity = 0;

  // The reactor: cold rings with hot ones over them, faded in as the core heats.
  for (const [name, size, draw] of [['Outer', 360, outerRing], ['Middle', 270, middleRing], ['Inner', 190, innerRing]]) {
    picture(f.label(`Ring${name}`, '', cx - size / 2, cy - size / 2, size, size), draw(COLD), 'contain');
    const hot = picture(f.label(`Hot${name}`, '', cx - size / 2, cy - size / 2, size, size), draw(HOT), 'contain');
    hot._children.Transform.opacity = 0;
  }
  // The heart of it (the knob below is the Core: its value is what this shows).
  glow(f.label('Heart', '', cx - 55, cy - 55, 110, 110, { fill: 'FF1F6FFF', radius: 55 }), 'CC3FA9FF', 34);
  // Shockwaves and flashes: nothing until a scene says so.
  for (let i = 1; i <= 3; i += 1) {
    const shock = picture(f.label(`Shock${i}`, '', cx - 120, cy - 120, 240, 240), RING, 'contain');
    shock._children.Transform.opacity = 0;
  }
  const flash = f.label('Flash', '', 0, 0, RW, RH, { fill: 'FFEAF6FF' });
  flash._children.Transform.opacity = 0;
  const scramWash = f.label('ScramWash', '', 0, 0, RW, RH, { fill: 'FFFF2020' });
  scramWash._children.Transform.opacity = 0;
  const critical = glow(f.label('Critical', 'CRITICAL', cx - 110, cy - 16, 220, 32, { size: 24, colour: 'FFFFFFFF', spacing: 6 }), 'FFFF3B1F', 16);
  critical._children.Transform.opacity = 0;
  // The warning's ink flickers of its own while it shows (a loop all the time, on its words' colour,
  // so it never fights the scene that shows and hides it).
  own(critical, 'flicker', { kind: 'keyframes', trigger: { type: 'always' }, duration: 520, delay: 0, easing: 'linear', iterations: 'infinite', direction: 'alternate',
    targets: [{ path: 'Transform' }], frames: [{ at: 0, text: 'FFFFFFFF' }, { at: 0.5, text: 'FFFFD9C9' }, { at: 1, text: 'FFFF5A3C' }] });
  const scramWord = glow(f.label('ScramWord', 'SCRAM', cx - 160, cy - 40, 320, 80, { size: 64, colour: 'FFFFE9E6', spacing: 14 }), 'FFFF2A1A', 24);
  scramWord._children.Transform.opacity = 0;

  // The header.
  glow(f.label('Title', 'REACTOR', 40, 26, 380, 60, { size: 48, colour: 'FFE6F4FF', spacing: 14, align: 'left' }), '993FD2FF', 18);
  f.label('Subtitle', 'COLD FUSION  ·  UNIT 7', 44, 88, 380, 22, { size: 13, colour: 'FF5FA8C8', family: 'JetBrains Mono', weight: 500, spacing: 3, align: 'left' });

  // The screen: its first line the operator's, its second the core, live, rolling as it changes.
  const lcd = f.add('LcdDisplay', 'Status', 640, 26, 320, 86);
  onPalette(lcd, 'vfdCyan');
  Object.assign(lcd._children.Display, { rows: 2, cols: 16, lines: ['UNIT 7  STANDBY', 'CORE {value}%'], valueSourceId: f.ids.Core ?? '', valueMin: 0, valueMax: 100, valuePrecision: 0, splashText: 'REACTOR|UNIT 7' });

  // The core's own knob: turn it, and the panel follows.
  const knob = f.add('Knob', 'Core', cx - 66, 462, 132, 132, { Behavior: { min: 0, max: 100, step: 1, precision: 0, defaultValue: 0, defaultCurrentValue: 0 }, Mouse: { dragMode: 'vertical' } });
  lcd._children.Display.valueSourceId = knob._children.Core.id;
  f.label('CoreName', 'CORE', cx - 60, 596, 120, 20, { size: 13, colour: 'FF8FD3FF', family: 'JetBrains Mono', weight: 600, spacing: 4 });
  wear(knob, ['ce:knob:number-stream', 'ce:knob:detent', 'ce:knob:glow'], carried, SET);
  // Hovered, it breathes; let go of, it finishes the breath it is in rather than snapping (release: round).
  own(knob, 'breathe', { kind: 'keyframes', trigger: { type: 'stateChange', from: ['*'], to: ['hover'] }, duration: 700, delay: 0, easing: 'inOutQuad',
    iterations: 'infinite', direction: 'alternate', release: 'round', targets: [{ path: 'Transform' }], frames: [{ at: 0, scale: 1 }, { at: 1, scale: 1.045 }] });

  // Two meters on the core, each with ballistics of its own: the heat lags, the flux overshoots.
  const temp = f.add('Meter', 'Temp', 52, 160, 54, 300);
  const flux = f.add('Meter', 'Flux', 132, 160, 54, 300);
  // Drawn in Graphite, which draws a meter plain, a bar filling its box: a set that draws its meter as
  // a device fits the device into the box at its own proportions, and a tall box gets a small one.
  for (const meter of [temp, flux]) {
    meter._children.Core.controlSetId = 'graphite';
    Object.assign(meter._children.Meter, {
      orientation: 'vertical', valueSourceId: knob._children.Core.id, segments: 18, segmentGap: 3, trackColour: 'FF0A1219',
      zones: [{ from: 0, colour: 'FF3FA9FF' }, { from: 0.6, colour: 'FFFFB547' }, { from: 0.85, colour: 'FFFF4A3A' }],
    });
  }
  wear(temp, ['ce:meter:lazy', 'ce:meter:sticky-peak', 'ce:meter:peak-flare'], carried, SET);
  wear(flux, ['ce:meter:bouncy', 'ce:meter:cascade', 'ce:meter:clip-shake'], carried, SET);
  f.label('TempName', 'TEMP', 40, 466, 78, 18, { size: 12, colour: 'FF8FD3FF', family: 'JetBrains Mono', weight: 600, spacing: 3 });
  f.label('FluxName', 'FLUX', 120, 466, 78, 18, { size: 12, colour: 'FF8FD3FF', family: 'JetBrains Mono', weight: 600, spacing: 3 });

  // The field and the scope, running themselves.
  const field = f.add('VectorJoystick', 'Field', 760, 140, 200, 200);
  wear(field, ['ce:joystick:comet', 'ce:joystick:lit-grid', 'ce:joystick:figure-eight', 'ce:joystick:touch-ripple'], carried, SET);
  f.label('FieldName', 'CONTAINMENT FIELD', 760, 344, 200, 18, { size: 11, colour: 'FF8FD3FF', family: 'JetBrains Mono', weight: 600, spacing: 2 });
  const scope = f.add('PixelDisplay', 'Scope', 760, 372, 200, 88);
  wear(scope, ['ce:pixel:wave', 'ce:pixel:crt-on', 'ce:pixel:afterglow'], carried, SET);

  // The trims: three small knobs, each wearing its own way of answering a hand.
  [['Gain', 'ce:knob:odometer', 'ce:knob:spring'], ['Damp', 'ce:knob:delta', 'ce:knob:snap'], ['Flow', 'ce:knob:tip-label', 'ce:knob:glide']].forEach(([name, a, b], i) => {
    const trim = f.add('Knob', name, 650 + i * 110, 484, 84, 84, { Behavior: { defaultValue: 0.35 + i * 0.15, defaultCurrentValue: 0.35 + i * 0.15 }, Mouse: { dragMode: 'vertical' } });
    wear(trim, [a, b], carried, SET);
    // Double-clicked, it pops; again while it pops, it carries on from where it is (again: carry).
    own(trim, 'pop', { kind: 'keyframes', trigger: { type: 'event', event: 'doubleClick' }, duration: 420, delay: 0, easing: 'outQuad', iterations: 1, direction: 'normal',
      again: 'carry', targets: [{ path: 'Transform' }], frames: [{ at: 0, scale: 1 }, { at: 0.45, scale: 1.18, rotate: 8 }, { at: 1, scale: 1, rotate: 0 }] });
    f.label(`${name}Name`, name.toUpperCase(), 650 + i * 110 - 8, 572, 100, 18, { size: 12, colour: 'FF8FD3FF', family: 'JetBrains Mono', weight: 600, spacing: 3 });
  });

  // IGNITE, held to confirm: its lamp fills over the hold, and firing it starts the Ignition scene.
  const ignite = f.add('TimedButton', 'Ignite', 40, 510, 150, 74, { Text: { content: 'IGNITE' } });
  Object.assign(ignite._children.Behavior, { subtype: 'hold_to_confirm', holdDuration: 900 });
  // A key with a lamp that can fill: Aerospace's hex key, on a panel otherwise drawn in Edge light.
  ignite._children.Core.controlSetId = 'aerospace';
  wear(ignite, ['ce:button:lamp-fills', 'ce:button:confirmed', 'ce:button:sink'], carried, SET);
  // SCRAM: an alarm that pulses, a jelly press.
  const scram = f.add('Button', 'Scram', 214, 510, 150, 74, { Text: { content: 'SCRAM' } });
  // And its red-lamped twin from the Laboratory set.
  scram._children.Core.controlSetId = 'laboratory';
  for (const key of [ignite, scram]) Object.assign(key._children.Text._children.Font, { size: 13, family: 'JetBrains Mono', weight: 'Bold', weightValue: 700, letterSpacing: 3 });
  wear(scram, ['ce:button:alarm', 'ce:button:jelly'], carried, SET);
  f.label('Hint', 'turn CORE  ·  hold IGNITE  ·  press SCRAM', 40, 606, 330, 18, { size: 11, colour: 'FF5F7F92', family: 'JetBrains Mono', weight: 400, align: 'left' });

  // --- Scene 1, Boot: as the panel opens ----------------------------------------------------------
  const rings = ['RingOuter', 'RingMiddle', 'RingInner'];
  f.clip('Hull', 'Transform', 0, frames([{ at: 0, opacity: 0 }, { at: 1, opacity: 1 }]), 500);
  f.clip('Hull', 'Patterns.pattern1', 200, fx('pattern:fadeIn'), 900);
  rings.forEach((ring, i) => f.clip(ring, 'Transform', 250 + i * 170, frames([{ at: 0, scale: 0.15, rotate: -140, opacity: 0 }, { at: 0.7, scale: 1.06, rotate: 8, opacity: 1 }, { at: 1, scale: 1, rotate: 0, opacity: 1 }], { easing: 'outCubic' }), 1100));
  f.clip('Heart', 'Transform', 900, frames([{ at: 0, scale: 0, fill: 'FF05090F' }, { at: 0.55, scale: 1.3, fill: 'FFBFE9FF' }, { at: 1, scale: 1, fill: 'FF1F6FFF' }], { easing: 'outQuad' }), 800);
  f.clip('Title', 'Text', 300, text('typewriter', 'in', { stagger: 75, duration: 180 }), 800);
  f.clip('Title', 'Text', 1400, text('shimmer', 'in', { colour: 'FFFFFFFF', stagger: 50, duration: 450 }), 900);
  f.clip('Subtitle', 'Text', 900, text('reel', 'in', { stagger: 40, duration: 500, spins: 5 }), 1000);
  ['Temp', 'Flux'].forEach((name, i) => f.clip(name, 'Value', 600 + i * 150, { kind: 'value', easing: 'inOutCubic', frames: [{ at: 0, value: 0 }, { at: 0.5, value: 1 }, { at: 1 }] }, 1400));
  ['Gain', 'Damp', 'Flow'].forEach((name, i) => f.clip(name, 'Value', 1200 + i * 140, { kind: 'value', easing: 'outBack', frames: [{ at: 0, value: 0 }, { at: 1 }] }, 900));
  ['Ignite', 'Scram', 'Gain', 'Damp', 'Flow', 'Core'].forEach((name, i) => f.clip(name, 'Transform', 1500 + i * 90, frames([{ at: 0, scale: 0.4, opacity: 0, y: 24 }, { at: 0.7, scale: 1.06, opacity: 1, y: -3 }, { at: 1, scale: 1, opacity: 1, y: 0 }], { easing: 'outCubic' }), 600));
  ['Field', 'Scope', 'Status', 'Temp', 'Flux'].forEach((name, i) => f.clip(name, 'Transform', 700 + i * 120, frames([{ at: 0, opacity: 0, x: name === 'Temp' || name === 'Flux' ? -40 : 40 }, { at: 1, opacity: 1, x: 0 }], { easing: 'outCubic' }), 700));

  // --- Scene 2, Output: the core's value is its playhead ------------------------------------------
  const out = 1;
  [['RingOuter', 540], ['RingMiddle', -900], ['RingInner', 1440]].forEach(([ring, turn]) => {
    f.clip(ring, 'Transform', 0, frames([{ at: 0, rotate: 0 }, { at: 1, rotate: turn }]), 1000, out);
    f.clip(`Hot${ring.slice(4)}`, 'Transform', 0, frames([{ at: 0, rotate: 0, opacity: 0 }, { at: 0.45, opacity: 0 }, { at: 1, rotate: turn, opacity: 1 }]), 1000, out);
  });
  f.clip('Heart', 'Transform', 0, frames([{ at: 0, scale: 0.86, fill: 'FF1F6FFF' }, { at: 0.45, scale: 1.02, fill: 'FF7FD8FF' }, { at: 0.7, scale: 1.12, fill: 'FFFFB347' }, { at: 0.88, scale: 1.22, fill: 'FFFF5A2A' }, { at: 1, scale: 1.34, fill: 'FFFFF6EC' }]), 1000, out);
  f.clip('Heat', 'Transform', 0, frames([{ at: 0, opacity: 0 }, { at: 0.5, opacity: 0 }, { at: 1, opacity: 1 }]), 1000, out);
  f.clip('Critical', 'Transform', 0, frames([{ at: 0, opacity: 0, scale: 0.8 }, { at: 0.8, opacity: 0, scale: 0.8 }, { at: 0.86, opacity: 1, scale: 1.15 }, { at: 1, opacity: 1, scale: 1 }]), 1000, out);

  // --- Scene 3, Ignition: IGNITE fired ---------------------------------------------------------------
  const ign = 2;
  [0, 170, 340].forEach((delay, i) => f.clip(`Shock${i + 1}`, 'Transform', delay, frames([{ at: 0, scale: 0.35, opacity: 0.95 }, { at: 1, scale: 4.6, opacity: 0 }], { easing: 'outCubic' }), 1300, ign));
  f.clip('Flash', 'Transform', 0, frames([{ at: 0, opacity: 0 }, { at: 0.08, opacity: 0.42 }, { at: 1, opacity: 0 }], { easing: 'outCubic' }), 560, ign);
  // The shudder goes out from the core: each control shakes as the wave reaches it.
  const shake = (amp) => frames([{ at: 0, x: 0, y: 0 }, { at: 0.15, x: -amp, y: amp * 0.6 }, { at: 0.3, x: amp, y: -amp * 0.5 }, { at: 0.45, x: -amp * 0.6, y: amp * 0.4 }, { at: 0.6, x: amp * 0.4, y: -amp * 0.3 }, { at: 0.8, x: -amp * 0.2, y: amp * 0.1 }, { at: 1, x: 0, y: 0 }]);
  const centreOf = (name) => {
    const control = f.controlById(f.ids[name]);
    const t = control._children.Transform;
    return [t.x + t.width / 2, t.y + t.height / 2];
  };
  for (const name of ['Title', 'Subtitle', 'Status', 'Temp', 'Flux', 'Field', 'Scope', 'Core', 'Gain', 'Damp', 'Flow', 'Ignite', 'Scram', ...rings]) {
    const [x, y] = centreOf(name);
    const distance = Math.hypot(x - cx, y - cy);
    f.clip(name, 'Transform', 120 + Math.round(distance * 0.9), shake(rings.includes(name) ? 5 : 7), 520, ign);
  }
  f.clip('Title', 'Text', 260, text('explode', 'in', { split: 'letter', stagger: 45, duration: 520, scatter: 60, scale: 2.2 }), 1000, ign);
  f.clip('Subtitle', 'Text', 1300, text('reel', 'in', { stagger: 30, duration: 420, spins: 4 }), 900, ign);

  // --- Scene 4, Scram: SCRAM pressed ----------------------------------------------------------------
  const scr = 3;
  f.clip('ScramWash', 'Transform', 0, frames([{ at: 0, opacity: 0 }, { at: 0.1, opacity: 0.45 }, { at: 0.3, opacity: 0.1 }, { at: 0.45, opacity: 0.35 }, { at: 1, opacity: 0 }], { easing: 'outQuad' }), 1500, scr);
  f.clip('ScramWord', 'Transform', 0, frames([{ at: 0, opacity: 0, scale: 1.8 }, { at: 0.12, opacity: 1, scale: 1 }, { at: 0.75, opacity: 1, scale: 1 }, { at: 1, opacity: 0, scale: 0.9 }], { easing: 'outCubic' }), 1600, scr);
  f.clip('ScramWord', 'Text', 0, text('explode', 'in', { split: 'letter', stagger: 40, duration: 300, scatter: 30, scale: 1.6 }), 700, scr);
  for (const ring of rings) f.clip(ring, 'Transform', 60, shake(4), 600, scr);

  f.script('Reactor', REACTOR_SCRIPT);
  const panel = f.scenes([
    { name: 'Boot', length: 3200, loop: false, markers: [{ at: 3000, action: 'booted' }] },
    { name: 'Output', length: 1000, trigger: { type: 'script' }, loop: false, clock: { source: 'value', control: 'Core', follow: 'smooth' } },
    { name: 'Ignition', length: 2900, trigger: { type: 'state', controlId: ignite._children.Core.id, to: 'executed' }, loop: false, markers: [{ at: 200, action: 'ignite' }, { at: 2800, action: 'stable' }] },
    { name: 'Scram', length: 1600, trigger: { type: 'event', controlId: scram._children.Core.id, event: 'click' }, loop: false, markers: [{ at: 60, action: 'scram' }] },
  ]);
  // A firing while the ignition still plays is let to finish; so is a second SCRAM.
  panel.animationScenes[2].again = 'finish';
  panel.animationScenes[3].again = 'finish';
  panel.animationPresets = [...carried.values()];
  return panel;
}

// --- Night Drive ---------------------------------------------------------------------------------

const NW = 1000;
const NH = 640;
const NSET = 'neon';
// The road, in perspective: something `z` ahead is drawn `F / z` below the horizon, at `1 / z` of
// its size, and `X * F / z` to the side of the middle for `X` to the side of the road's.
const HORIZON = 300;
const F = 300;
const Z_FAR = 14;
const Z_NEAR = 1.15;
// The journey: this many pixels of road pulled toward you take it from sunset to the city.
const SPAN = 3000;
const JOURNEY = 20000;
const MILES = 50;
/** The road's perspective, for the tests. */
export const ROAD = Object.freeze({ HORIZON, F, Z_FAR, Z_NEAR, SPAN, JOURNEY, MILES });

const r1 = (n) => Number(n.toFixed(1));
const r3 = (n) => Number(n.toFixed(3));
const r5 = (n) => Number(n.toFixed(5));

/**
 * Frames for something that comes down the road again and again: `cycles` times over the scene,
 * `phase` of the way along at its start. `pose(z, p)` is how it is drawn `z` ahead, `p` of the way
 * from the far end. Depth falls evenly with the road travelled, so it creeps at the horizon and
 * rushes past at the end, as a road does; between the samples it moves in straight lines. At the
 * end of each pass it jumps back to the far end in a ten-thousandth of the scene, unseen under the
 * dashboard.
 */
function approach(cycles, phase, pose, samples = [0, 0.3, 0.6, 0.84, 1]) {
  const depth = (p) => Z_FAR - (Z_FAR - Z_NEAR) * p;
  const out = [];
  const put = (u, p) => out.push({ at: r5(u), ...pose(depth(p), p) });
  put(0, phase);
  for (let c = 0; c <= cycles; c += 1) {
    for (const s of samples) {
      if (s === 0) continue;
      const u = (c + s - phase) / cycles;
      if (u <= 0 || u >= 1) continue;
      if (s === 1) { put(u - 0.0001, 1); put(u, 0); } else put(u, s);
    }
  }
  // Where it is as the scene ends: as far along as it started, or, starting at the far end, at the
  // near end of its last pass.
  put(1, phase === 0 ? 1 : phase);
  return out;
}

/** The sun of the genre: a disc from gold to rose, its lower half cut into bands that widen. */
function sunDisc() {
  const bands = [[128, 3], [146, 5], [164, 7], [182, 9], [200, 11], [218, 13]]
    .map(([y, h]) => `<rect x="0" y="${y}" width="240" height="${h}" fill="#000"/>`).join('');
  return svg(`<defs><linearGradient id="g" x1="0" y1="0" x2="0" y2="1"><stop offset="0" stop-color="#ffe66b"/><stop offset="0.55" stop-color="#ff8a4c"/><stop offset="1" stop-color="#ff2f8e"/></linearGradient>`
    + `<mask id="m"><rect width="240" height="240" fill="#fff"/>${bands}</mask></defs>`
    + '<circle cx="120" cy="120" r="118" fill="url(#g)" mask="url(#m)"/>', 240, 240);
}

/** A ridge of peaks: `peaks` of [x, height] along a `w` wide strip, filled, its edge lit. */
function ridge(w, h, peaks, fill, edge) {
  const points = [[0, h], ...peaks.map(([x, y]) => [x, h - y]), [w, h]].map(([x, y]) => `${x},${y}`).join(' ');
  const line = peaks.map(([x, y]) => `${x},${h - y}`).join(' ');
  return svg(`<polygon points="${points}" fill="${fill}"/><polyline points="${line}" fill="none" stroke="${edge}" stroke-width="1.6" stroke-opacity="0.7"/>`, w, h);
}

function skyline(seed) {
  const next = seeded(seed);
  const towers = [];
  const windows = [];
  let x = 0;
  while (x < 600) {
    const w = 22 + Math.round(next() * 34);
    const h = 40 + Math.round(next() * (x > 200 && x < 420 ? 110 : 70));
    towers.push(`<rect x="${x}" y="${150 - h}" width="${w}" height="${h}" fill="#140a2a"/>`);
    for (let wy = 150 - h + 6; wy < 146; wy += 7) {
      for (let wx = x + 4; wx < x + w - 4; wx += 6) {
        if (next() < 0.16) windows.push(`<rect x="${wx}" y="${wy}" width="3" height="3" fill="${next() < 0.7 ? '#ffd36b' : '#5ff4ff'}"/>`);
      }
    }
    x += w + 2 + Math.round(next() * 6);
  }
  const spire = '<rect x="296" y="0" width="3" height="40" fill="#140a2a"/><circle cx="297.5" cy="2" r="2.5" fill="#ff3d6e"/>';
  return svg(`${spire}${towers.join('')}${windows.join('')}`, 600, 150);
}

const PALM = svg('<path d="M58 200 Q50 130 64 62" fill="none" stroke="#07020d" stroke-width="9" stroke-linecap="round"/>'
  + [[-62, 18], [-40, -14], [-6, -30], [30, -22], [58, 6], [70, 34]].map(([dx, dy]) => `<path d="M64 62 Q${64 + dx * 0.55} ${62 + dy - 16} ${64 + dx} ${62 + dy + 22}" fill="none" stroke="#07020d" stroke-width="7" stroke-linecap="round"/>`).join(''), 140, 200);

/** The road from the horizon to the bottom edge: its surface, and its edges lit. */
const ROAD_DRAWING = svg(`<polygon points="497,0 503,0 760,340 240,340" fill="#0b0614"/>`
  + '<polyline points="497,0 240,340" fill="none" stroke="#3fe0ff" stroke-width="3"/><polyline points="503,0 760,340" fill="none" stroke="#3fe0ff" stroke-width="3"/>', 1000, 340);
const GRID = svg(Array.from({ length: 31 }, (_, i) => { const x = -2500 + i * 200; return `<line x1="500" y1="0" x2="${x}" y2="340" stroke="#ff2bd6" stroke-width="1.4" stroke-opacity="0.55"/>`; }).join(''), 1000, 340);
// Headlights: a pool on the road, brightest under the car and gone well short of the horizon, with a
// fainter spill past its edges.
const BEAMS = svg('<defs><linearGradient id="b" x1="0" y1="1" x2="0" y2="0"><stop offset="0" stop-color="#fff4d6" stop-opacity="0.9"/><stop offset="0.55" stop-color="#fff4d6" stop-opacity="0.35"/><stop offset="1" stop-color="#fff4d6" stop-opacity="0"/></linearGradient>'
  + '<linearGradient id="w" x1="0" y1="1" x2="0" y2="0"><stop offset="0" stop-color="#ffe3a8" stop-opacity="0.35"/><stop offset="1" stop-color="#ffe3a8" stop-opacity="0"/></linearGradient></defs>'
  + '<polygon points="150,170 470,40 530,40 850,170" fill="url(#w)"/><polygon points="290,170 488,52 512,52 710,170" fill="url(#b)"/>', 1000, 170);
const MOON = svg('<defs><mask id="c"><rect width="60" height="60" fill="#fff"/><circle cx="40" cy="22" r="22" fill="#000"/></mask></defs><circle cx="30" cy="30" r="24" fill="#f4ecff" mask="url(#c)"/>', 60, 60);
const STREAK = svg('<defs><linearGradient id="s" x1="1" y1="0" x2="0" y2="0"><stop offset="0" stop-color="#fff"/><stop offset="1" stop-color="#fff" stop-opacity="0"/></linearGradient></defs><rect x="0" y="2" width="120" height="2" rx="1" fill="url(#s)"/>', 120, 6);

export const NIGHT_SCRIPT = `// The trip computer. The journey is a scene whose playhead is the road: pull it toward you and it
// moves, flick it and let go and it carries on and slows (its clock: a drag, released to carry).
// Its markers come by as it goes, one every 60 px of road, and how soon each comes after the last is
// the speed: the meter's own ballistics carry the needle there. When they stop coming, it falls back.
var lastAt = 0;
var km = 0;
var idle = '';
function line(screen, row, words) { ce.components.lcd.text(screen, row, words); }
function odometer() {
  var t = km.toFixed(1);
  while (t.length < 6) t = '0' + t;
  line('Trip', 2, 'ODO ' + t + ' KM');
}
defineAction('mile', function () {
  var now = ce.time.now();
  var gap = lastAt ? now - lastAt : 500;
  lastAt = now;
  km += 0.4;
  odometer();
  ce.components.meter.value('Speedo', Math.min(240, Math.round(4800 / Math.max(gap, 20))));
  if (idle) stopTimer(idle);
  idle = after(Math.min(1500, gap * 1.8 + 150), function () {
    idle = '';
    lastAt = 0;
    ce.components.meter.value('Speedo', 0);
  });
});
defineAction('dusk', function () { line('Trip', 1, '19:25    DUSK'); });
defineAction('night', function () { line('Trip', 1, '21:40   NIGHT'); });
defineAction('city', function () { line('Trip', 1, '23:50 CITY AHEAD'); });
defineAction('arrive', function () { line('Trip', 1, '00:00  ARRIVED'); });

// The radio: the station is whichever the dial is near.
var STATIONS = [[88.3, 'SUNSET 88'], [91.7, 'VAPOR WAVE'], [95.1, 'GRID FM'], [99.9, 'MIDNIGHT'], [103.5, 'NEON TALK'], [106.2, 'LAST EXIT']];
var tuned = '';
watch('Tune', function (mhz) {
  var name = '~ static ~';
  for (var i = 0; i < STATIONS.length; i += 1) if (Math.abs(mhz - STATIONS[i][0]) < 0.6) name = STATIONS[i][1];
  if (name !== tuned) { tuned = name; line('Radio', 2, name); }
});

line('Trip', 1, '18:40  SUNSET');
odometer();
// The sky's parallax follows the pointer across it; until it does, the view looks straight ahead.
ce.anim.seek('Parallax', 0.5);
`;

function nightDrive() {
  const f = showpiece('night-drive', 'Night Drive', { bg: 'FF05010A', width: NW, height: NH, set: NSET });
  const carried = new Map();

  // --- The sky, back to front ----------------------------------------------------------------------
  gradient(f.label('SkyDay', '', 0, 0, NW, HORIZON + 4), 180, [[0, '#120a33'], [45, '#4a1a66'], [76, '#c2346b'], [100, '#ff8a3d']]);
  const nightSky = gradient(f.label('SkyNight', '', 0, 0, NW, HORIZON + 4), 180, [[0, '#010210'], [70, '#0a0d2c'], [100, '#2c1248']]);
  nightSky._children.Transform.opacity = 0;
  const stars = picture(f.label('Stars', '', 0, 0, NW, 240), starTile(7, 90, 0.4, 1.4, NW, 240), 'cover');
  stars._children.Transform.opacity = 0;
  const moon = picture(f.label('Moon', '', 790, 50, 60, 60), MOON, 'contain');
  glow(moon, 'AAE9DDFF', 18);
  moon._children.Transform.opacity = 0;
  ['Shoot1', 'Shoot2'].forEach((name, i) => {
    const streak = picture(f.label(name, '', 560 + i * 180, 40 + i * 30, 120, 6), STREAK, 'fill');
    streak._children.Transform.opacity = 0;
  });
  radial(f.label('SunGlow', '', 300, 30, 400, 400), [[0, 'rgba(255,120,90,0.55)'], [40, 'rgba(255,80,120,0.2)'], [100, 'rgba(0,0,0,0)']]);
  picture(f.label('Sun', '', 380, 110, 240, 240), sunDisc(), 'contain');
  picture(f.label('MountainsFar', '', -100, HORIZON - 120, 1200, 120),
    ridge(1200, 120, [[0, 30], [90, 70], [170, 40], [260, 96], [340, 52], [430, 78], [520, 34], [600, 58], [700, 30], [780, 88], [860, 46], [950, 104], [1040, 60], [1120, 82], [1200, 40]], '#3b1856', '#ff5fd2'), 'fill');
  // The city, in front of the far ridge and behind the near one, whose middle is low: it comes up
  // over the horizon at the end of the drive, its glow first.
  radial(f.label('CityGlow', '', 150, HORIZON - 190, 700, 240), [[0, 'rgba(255,43,214,0.5)'], [45, 'rgba(255,60,160,0.18)'], [100, 'rgba(0,0,0,0)']], { centerY: 80 })._children.Transform.opacity = 0;
  picture(f.label('City', '', 200, HORIZON - 150, 600, 150), skyline(11), 'contain');
  picture(f.label('MountainsNear', '', -200, HORIZON - 90, 1400, 90),
    ridge(1400, 90, [[0, 70], [110, 88], [220, 40], [300, 20], [420, 12], [560, 6], [700, 4], [840, 8], [980, 14], [1100, 36], [1200, 74], [1300, 60], [1400, 84]], '#1a0b2b', '#8a4dff'), 'fill');
  const horizonGlow = gradient(f.label('HorizonGlow', '', 0, HORIZON - 3, NW, 6), 90, [[0, 'rgba(255,43,214,0)'], [50, 'rgba(255,170,90,1)'], [100, 'rgba(255,43,214,0)']]);
  glow(horizonGlow, 'FFFF2BD6', 16);

  // --- The ground ------------------------------------------------------------------------------------
  gradient(f.label('Ground', '', 0, HORIZON, NW, NH - HORIZON), 180, [[0, '#1a0630'], [100, '#04010a']]);
  picture(f.label('Grid', '', 0, HORIZON, NW, 340), GRID, 'fill');
  const crossLines = [];
  for (let i = 0; i < 4; i += 1) {
    crossLines.push(glow(f.label(`Line${i + 1}`, '', 0, HORIZON - 1, NW, 2, { fill: 'FFFF2BD6' }), 'FFFF2BD6', 6));
  }
  picture(f.label('Road', '', 0, HORIZON, NW, 340), ROAD_DRAWING, 'fill');
  const beams = picture(f.label('Beams', '', 0, 300, NW, 170), BEAMS, 'fill');
  beams._children.Transform.opacity = 0;
  // Down the middle, the dashes; at the sides, posts with lamps; further out, palms. Each is drawn as
  // it is a step ahead (z = 1) and scaled about its middle: a dash lies on the road, so its middle
  // comes down as the road does; a post or a palm stands on it, so its middle, half its height above
  // its feet, comes down that much less.
  const dashes = Array.from({ length: 4 }, (_, i) => f.label(`Dash${i + 1}`, '', 494, HORIZON + F - 30, 12, 60, { fill: 'FFF5F0FF', radius: 3 }));
  const posts = [];
  for (const [side, sign] of [['L', -1], ['R', 1]]) {
    for (let i = 0; i < 3; i += 1) {
      const post = glow(f.label(`Post${side}${i + 1}`, '', 500 + sign * 1.08 * F - 5, HORIZON + F - 60, 10, 60, { fill: sign < 0 ? 'FFFFB347' : 'FFFF3D6E', radius: 2 }), sign < 0 ? 'FFFFB347' : 'FFFF3D6E', 10);
      posts.push({ post, sign, i });
    }
  }
  const palms = [];
  for (const [side, sign] of [['L', -1], ['R', 1]]) {
    for (let i = 0; i < 2; i += 1) palms.push({ palm: picture(f.label(`Palm${side}${i + 1}`, '', 500 + sign * 1.9 * F - 70, HORIZON + F - 200, 140, 200), PALM, 'contain'), sign, i });
  }

  // --- What is drawn over the view -------------------------------------------------------------------
  const title = glow(f.label('Title', 'NIGHT DRIVE', 36, 22, 420, 54, { size: 44, colour: 'FFFFD6F4', spacing: 10, align: 'left' }), 'FFFF2BD6', 18);
  const subtitle = f.label('Subtitle', 'AN EVENING, ONE HAND ON THE ROAD', 40, 78, 420, 20, { size: 12, colour: 'FFFFA3D9', family: 'JetBrains Mono', weight: 500, spacing: 3, align: 'left' });
  const hint = glow(f.label('RoadHint', 'PULL THE ROAD TOWARD YOU  ·  FLICK IT AND LET GO', 200, 420, 600, 22, { size: 13, colour: 'FFE6FBFF', family: 'JetBrains Mono', weight: 600, spacing: 2 }), 'FF3FE0FF', 10);
  const arrived = glow(f.label('Arrived', 'NEON CITY', 250, 70, 500, 70, { size: 58, colour: 'FFFFF1FB', spacing: 16 }), 'FFFF2BD6', 26);
  arrived._children.Transform.opacity = 0;
  // Black over the view as it opens (the dashboard comes in by itself), under the two places the hand
  // goes, so it is never in the way of one.
  const curtain = f.label('Curtain', '', 0, 0, NW, 470, { fill: 'FF000000' });
  curtain._children.Transform.opacity = 0;
  // Where the hand goes: over the sky, the pointer; over the road, a drag.
  f.label('SkyTouch', '', 0, 0, NW, HORIZON);
  f.label('RoadTouch', '', 0, HORIZON, NW, 170);

  // --- The dashboard -----------------------------------------------------------------------------------
  gradient(f.label('Dash', '', 0, 470, NW, 170), 180, [[0, '#1b1028'], [100, '#07030d']]);
  const dashLine = gradient(f.label('DashLine', '', 0, 468, NW, 3), 90, [[0, 'rgba(63,224,255,0.1)'], [35, 'rgba(63,224,255,1)'], [50, 'rgba(255,43,214,1)'], [65, 'rgba(63,224,255,1)'], [100, 'rgba(63,224,255,0.1)']]);
  glow(dashLine, 'FF3FE0FF', 10);
  const speedo = f.add('Meter', 'Speedo', 40, 482, 180, 140);
  speedo._children.Core.controlSetId = 'graphite';
  Object.assign(speedo._children.Meter, {
    orientation: 'arc', value: 0, valueMin: 0, valueMax: 240, valuePrecision: 0, valueSuffix: '', segments: 24, segmentGap: 2,
    trackColour: 'FF1A1028', zones: [{ from: 0, colour: 'FF3FE0FF' }, { from: 0.55, colour: 'FFFF5FD2' }, { from: 0.82, colour: 'FFFF3D3D' }],
    showTicks: true, tickCount: 4, showScaleLabels: true,
  });
  // The needle springs to each new speed and past it (bouncy), the peak holds a moment, and a speed
  // over the red line throws a word.
  wear(speedo, ['ce:meter:bouncy', 'ce:meter:sticky-peak', 'ce:meter:over-thrown'], carried, NSET);
  f.label('SpeedoName', 'KM/H', 90, 616, 80, 16, { size: 11, colour: 'FF8FE9FF', family: 'JetBrains Mono', weight: 600, spacing: 3 });

  const trip = f.add('LcdDisplay', 'Trip', 250, 498, 320, 84);
  onPalette(trip, 'amber');
  Object.assign(trip._children.Display, { rows: 2, cols: 16, lines: ['18:40  SUNSET', 'ODO 0000.0 KM'], changeEffect: 'roll', splashText: 'NIGHT DRIVE|TRIP COMPUTER' });
  f.label('TripName', 'TRIP', 370, 588, 80, 16, { size: 11, colour: 'FFFFC46B', family: 'JetBrains Mono', weight: 600, spacing: 3 });

  const radio = f.add('LcdDisplay', 'Radio', 600, 498, 220, 84);
  onPalette(radio, 'vfdCyan');
  Object.assign(radio._children.Display, { rows: 2, cols: 11, lines: ['FM {value}', 'SUNSET 88'], valuePrecision: 1, changeEffect: 'flicker' });
  const tune = f.add('Knob', 'Tune', 838, 494, 66, 66, { Behavior: { min: 87.5, max: 108, step: 0.1, precision: 1, defaultValue: 88.3, defaultCurrentValue: 88.3 }, Mouse: { dragMode: 'vertical' } });
  radio._children.Display.valueSourceId = tune._children.Core.id;
  wear(tune, ['ce:knob:detent', 'ce:knob:glow'], carried, NSET);
  f.label('TuneName', 'TUNE', 831, 566, 80, 16, { size: 11, colour: 'FF8FE9FF', family: 'JetBrains Mono', weight: 600, spacing: 3 });
  const lights = f.add('ToggleButton', 'Lights', 912, 506, 80, 46, { Text: { content: '' } });
  // A slide switch with a lamp: Aerospace's, on a panel otherwise drawn in Neon.
  lights._children.Core.controlSetId = 'aerospace';
  f.label('LightsName', 'LIGHTS', 912, 566, 80, 16, { size: 11, colour: 'FF8FE9FF', family: 'JetBrains Mono', weight: 600, spacing: 3 });
  f.label('Hint', 'pull the road  ·  hover the sky', 640, 610, 300, 16, { size: 10, colour: 'FF7A5C8F', family: 'JetBrains Mono', weight: 400 });

  // --- Scene 1, Boot: as it opens --------------------------------------------------------------------
  f.clip('Curtain', 'Transform', 0, frames([{ at: 0, opacity: 1 }, { at: 1, opacity: 0 }], { easing: 'inOutQuad' }), 1200);
  f.clip('Title', 'Text', 500, text('fan', 'in', { stagger: 70, duration: 520 }), 1100);
  f.clip('Title', 'Text', 1700, text('shimmer', 'in', { colour: 'FFFFFFFF', stagger: 45, duration: 420 }), 900);
  f.clip('Subtitle', 'Text', 1100, text('typewriter', 'in', { stagger: 28, duration: 120 }), 1000);
  f.clip('RoadHint', 'Text', 2000, text('wipe', 'in', { stagger: 18, duration: 260 }), 900);
  f.clip('Speedo', 'Value', 1300, fx('value:reach'), 1100);
  ['Speedo', 'Trip', 'Radio', 'Tune', 'Lights'].forEach((name, i) => f.clip(name, 'Transform', 900 + i * 110, frames([{ at: 0, opacity: 0, y: 30 }, { at: 0.7, opacity: 1, y: -3 }, { at: 1, opacity: 1, y: 0 }], { easing: 'outCubic' }), 600));
  f.clip('DashLine', 'Transform', 700, fx('paint:sheen'), 1200);

  // --- Scene 2, Glow: always, quietly --------------------------------------------------------------
  const glowScene = 1;
  f.clip('HorizonGlow', 'Transform', 0, frames([{ at: 0, opacity: 0.55, scale: 1 }, { at: 0.5, opacity: 1, scale: 1.01 }, { at: 1, opacity: 0.55, scale: 1 }], { easing: 'inOutQuad' }), 3600, glowScene);

  // --- Scene 3, Journey: the road is its playhead ----------------------------------------------------
  const go = 2;
  const keep = (name, list) => f.clip(name, 'Transform', 0, frames(list), JOURNEY, go);
  keep('SkyNight', [{ at: 0, opacity: 0 }, { at: 0.12, opacity: 0 }, { at: 0.35, opacity: 0.55 }, { at: 0.6, opacity: 0.95 }, { at: 1, opacity: 1 }]);
  keep('Sun', [{ at: 0, y: 0 }, { at: 0.48, y: 170 }, { at: 1, y: 170 }]);
  keep('SunGlow', [{ at: 0, y: 0, opacity: 1, scale: 1 }, { at: 0.3, y: 70, opacity: 0.9, scale: 1.25 }, { at: 0.5, y: 170, opacity: 0, scale: 1.4 }, { at: 1, y: 170, opacity: 0, scale: 1.4 }]);
  keep('Stars', [{ at: 0, opacity: 0 }, { at: 0.36, opacity: 0 }, { at: 0.7, opacity: 1 }, { at: 1, opacity: 1 }]);
  keep('Moon', [{ at: 0, opacity: 0, y: 90 }, { at: 0.45, opacity: 0, y: 90 }, { at: 0.78, opacity: 1, y: 0 }, { at: 1, opacity: 1, y: -8 }]);
  keep('CityGlow', [{ at: 0, opacity: 0, y: 60 }, { at: 0.7, opacity: 0, y: 60 }, { at: 0.95, opacity: 1, y: 0 }, { at: 1, opacity: 1, y: 0 }]);
  keep('City', [{ at: 0, y: 150, opacity: 0 }, { at: 0.68, y: 150, opacity: 0 }, { at: 0.7, y: 140, opacity: 1 }, { at: 0.95, y: 0, opacity: 1 }, { at: 1, y: 0, opacity: 1 }]);
  keep('Shoot1', [{ at: 0, opacity: 0, x: 0, y: 0 }, { at: 0.64, opacity: 0, x: 0, y: 0 }, { at: 0.655, opacity: 1, x: -40, y: 18 }, { at: 0.7, opacity: 0, x: -260, y: 120 }, { at: 1, opacity: 0, x: -260, y: 120 }]);
  keep('Shoot2', [{ at: 0, opacity: 0, x: 0, y: 0 }, { at: 0.84, opacity: 0, x: 0, y: 0 }, { at: 0.855, opacity: 1, x: -40, y: 18 }, { at: 0.9, opacity: 0, x: -260, y: 120 }, { at: 1, opacity: 0, x: -260, y: 120 }]);
  keep('RoadHint', [{ at: 0, opacity: 1 }, { at: 0.03, opacity: 0 }, { at: 1, opacity: 0 }]);
  keep('Title', [{ at: 0, opacity: 1, y: 0 }, { at: 0.06, opacity: 0, y: -20 }, { at: 1, opacity: 0, y: -20 }]);
  keep('Subtitle', [{ at: 0, opacity: 1, y: 0 }, { at: 0.05, opacity: 0, y: -14 }, { at: 1, opacity: 0, y: -14 }]);
  keep('Arrived', [{ at: 0, opacity: 0, scale: 0.6 }, { at: 0.93, opacity: 0, scale: 0.6 }, { at: 0.97, opacity: 1, scale: 1.08 }, { at: 1, opacity: 1, scale: 1 }]);
  // Small enough at the horizon to need no fading in.
  const cycles = 20;
  dashes.forEach((dash, i) => keep(dash._children.Core.name, approach(cycles, i / dashes.length, (z) => ({ y: r1(F / z - F), scale: r3(1 / z) }))));
  crossLines.forEach((line, i) => keep(line._children.Core.name, approach(cycles, i / crossLines.length, (z) => ({ y: r1(F / z) }))));
  for (const { post, sign, i } of posts) {
    const X = sign * 1.08;
    keep(post._children.Core.name, approach(cycles / 2, i / 3 + (sign > 0 ? 1 / 6 : 0), (z) => ({ x: r1(X * F * (1 / z - 1)), y: r1((F - 30) * (1 / z - 1)), scale: r3(1 / z) })));
  }
  for (const { palm, sign, i } of palms) {
    const X = sign * 1.9;
    keep(palm._children.Core.name, approach(cycles / 4, i / 2 + (sign > 0 ? 0.25 : 0), (z) => ({ x: r1(X * F * (1 / z - 1)), y: r1((F - 100) * (1 / z - 1)), scale: r3(1 / z) })));
  }

  // --- Scene 4, Parallax: the pointer across the sky is its playhead ---------------------------------
  const par = 3;
  f.clip('MountainsFar', 'Transform', 0, frames([{ at: 0, x: 30 }, { at: 1, x: -30 }]), 1000, par);
  f.clip('MountainsNear', 'Transform', 0, frames([{ at: 0, x: 90 }, { at: 1, x: -90 }]), 1000, par);

  // --- Scene 5, Lights: the switch's value is its playhead (the lamps catch, then hold) ----------------
  const lamp = 4;
  f.clip('Beams', 'Transform', 0, frames([{ at: 0, opacity: 0 }, { at: 0.12, opacity: 0.55 }, { at: 0.22, opacity: 0.05 }, { at: 0.36, opacity: 0.7 }, { at: 0.46, opacity: 0.15 }, { at: 0.7, opacity: 0.85 }, { at: 1, opacity: 0.9 }]), 1000, lamp);

  f.script('NightDrive', NIGHT_SCRIPT);
  const miles = Array.from({ length: MILES }, (_, k) => ({ at: Math.round(((k + 0.5) / MILES) * JOURNEY), action: 'mile' }));
  const times = [[0.22, 'dusk'], [0.5, 'night'], [0.8, 'city'], [0.985, 'arrive']].map(([u, action]) => ({ at: Math.round(u * JOURNEY) + 7, action }));
  const panel = f.scenes([
    { name: 'Boot', length: 3000, loop: false },
    { name: 'Glow', length: 3600, loop: true },
    { name: 'Journey', length: JOURNEY, trigger: { type: 'script' }, loop: false, clock: { source: 'drag', control: 'RoadTouch', span: SPAN, direction: 'down', follow: 'smooth', release: 'carry' },
      markers: [...miles, ...times].sort((a, b) => a.at - b.at) },
    { name: 'Parallax', length: 1000, trigger: { type: 'script' }, loop: false, clock: { source: 'pointerX', control: 'SkyTouch', follow: 'spring', release: 'stay' } },
    { name: 'Lights', length: 1000, trigger: { type: 'script' }, loop: false, clock: { source: 'value', control: 'Lights', follow: 'smooth' } },
  ]);
  panel.animationPresets = [...carried.values()];
  return panel;
}

export const SHOWPIECES = [
  ['reactor', reactor],
  ['night-drive', nightDrive],
];
