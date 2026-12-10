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
//   Deep Zoom   a dive of a million times, on the wheel. Six worlds, each a picture the size of the
//               panel and each the last one's middle tenth: a galaxy, a star and its planets, the
//               planet, a city at night from above, a studio under a lit skylight, the synth on its
//               desk; and at the bottom one real knob. A scene whose playhead is the wheel grows each
//               ten times a world, about the middle (frames along an exponential, a few to a tenfold),
//               turns the camera a little as it falls, names each world as it arrives (letters played
//               by the wheel, backwards on the way up) and fills a depth gauge. The knob's value is
//               another scene's playhead: each world's pattern of lights comes up in turn, from the
//               synth to the galaxy, and the script names on the screen under it how far the light
//               has climbed.
//
//   Storm       a coast at night, and you are the weather. The RAIN fader is the storm: a scene on its
//               value brings the clouds over and darkens the sky, roughens the sea and lets the rain
//               in a sheet at a time, eight sheets of drops (300 in all), each drop falling through
//               its sheet on a loop of its own that never shows its seam (`fallFrames`). The pointer's
//               speed across the sky is the wind: the script turns a sweep into the WIND knob's value,
//               which is another scene's playhead (the sheets lean, the pines bend about their feet),
//               and runs the clouds and the waves with it; it settles back to the storm's own when the
//               sweeps stop. A click on the sky strikes lightning there, the panel lights and shakes,
//               and the thunder comes as late as the strike is far. A barometer, a rain gauge, a wind
//               meter and a screen read it, each written only when its reading changes; the storm
//               rolls in by itself as the panel opens, and down to nothing it is a clear night with
//               the lighthouse turning.
//
// Everything here is the library's presets, frames and effects written out; the drawings are made
// for these panels.

import {
  svg, frames, text, fx, panelMaker, SHOWPIECE_KIND, pattern, patternNames, gradient, radial, picture, glow, RING, seeded, starTile, jitter,
} from './festivalKit.js';
import { COMPONENT_PRESETS } from '../src/CE_Application/stores/animationPresetLibrary.js';
import { applyPresetPatch } from '../src/CE_Application/utils/animationPresetModel.js';
import { setNestedValue } from '../src/CE_Application/stores/controlTreeUtils.js';
import { getControlSet } from '../src/CE_Application/models/controlSets.js';
import { resolveControlForSet } from '../src/CE_Application/models/controlSetFamilies.js';
import { LCD_PALETTES } from '../src/CE_Application/editor/LcdDisplayRenderer.svelte';

// No grid: in Preview a panel's grid is drawn over its background, and the Deep Zoom's space is see-through.
const showpiece = (id, name, options = {}) => panelMaker(id, name, { ...options, kind: SHOWPIECE_KIND, fields: { gridEnabled: false } });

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
// The journey: this many pixels of road pulled toward you take it from sunset to the city. Fluidly,
// a flick glides three times as far as it did smoothly, and flicks add up, so the road is longer
// than the 3000 it was: a flick is a fifth of the way, not a quarter. 4000 was the most a clock took
// when it was made; a drag may now be 20,000 (sceneFormat.js DRAG_SPAN_MAX), and the road stays as filmed.
const SPAN = 4000;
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
    { name: 'Journey', length: JOURNEY, trigger: { type: 'script' }, loop: false, clock: { source: 'drag', control: 'RoadTouch', span: SPAN, direction: 'down', follow: 'fluid', release: 'carry' },
      markers: [...miles, ...times].sort((a, b) => a.at - b.at) },
    { name: 'Parallax', length: 1000, trigger: { type: 'script' }, loop: false, clock: { source: 'pointerX', control: 'SkyTouch', follow: 'spring', release: 'stay' } },
    { name: 'Lights', length: 1000, trigger: { type: 'script' }, loop: false, clock: { source: 'value', control: 'Lights', follow: 'smooth' } },
  ]);
  panel.animationPresets = [...carried.values()];
  return panel;
}

// --- Deep Zoom ------------------------------------------------------------------------------------

const DW = 1000;
const DH = 640;
const DSET = 'machined';
/** Where every world is drawn about: the panel's middle. A world is the last one's middle tenth. */
const DC = [DW / 2, DH / 2];
/** Each world is ten times the last, and the dive passes six of them: a million times closer. */
const LEVELS = 6;
const STEP = 10;
/** The scene's length: a thousand ms a world, and the wheel's notches for the whole of it. */
const DIVE = 1000 * LEVELS;
const NOTCHES = 8 * LEVELS;
/** The camera turns as it falls, a few degrees a world, and is upright at the bottom. */
const ROLL = 7;
/** Frames a world: an exponential scale drawn as straight lines between this many a tenfold. */
const PER_DECADE = 8;
/** Where the knob ends, and its size there: to the right of the middle, so that on the way down it
 *  never covers the middle (it is always further from it than its own radius), where a hand scrolls. */
const KNOB_AT = [720, 320];
const KNOB_SIZE = 300;

export const DIVE_SHAPE = Object.freeze({ DW, DH, DC, LEVELS, STEP, DIVE, NOTCHES, ROLL, KNOB_AT, KNOB_SIZE });

/** The middle tenth of a world, where the next is: what the dive looks into. */
const INNER = [DC[0] - DW / STEP / 2, DC[1] - DH / STEP / 2, DW / STEP, DH / STEP];

const gaussian = (next) => () => { let s = 0; for (let i = 0; i < 4; i += 1) s += next(); return s / 2 - 1; };
const away = ([x, y], [cx, cy], r) => Math.hypot(x - cx, y - cy) >= r;
const inInner = ([x, y], pad = 0) => x > INNER[0] - pad && x < INNER[0] + INNER[2] + pad && y > INNER[1] - pad && y < INNER[1] + INNER[3] + pad;
/** A picture the size of the panel for a pattern's mask: a pattern's source may not hold ( ) or '. */
const tile = (body) => svg(body, DW, DH).replace(/[()']/g, (c) => `%${c.charCodeAt(0).toString(16).toUpperCase()}`);
const dot = (x, y, r, extra = '') => `<circle cx="${f1(x)}" cy="${f1(y)}" r="${Number(r.toFixed(2))}"${extra}/>`;
const starfield = (seed, count, keepOut = () => false, w = DW, h = DH) => {
  const next = seeded(seed);
  const out = [];
  for (let i = 0; i < count; i += 1) {
    const p = [next() * w, next() * h];
    const r = 0.35 + next() * 0.9;
    const o = 0.3 + next() * 0.6;
    if (!keepOut(p)) out.push(dot(p[0], p[1], r, ` fill-opacity="${o.toFixed(2)}"`));
  }
  return `<g fill="#fff">${out.join('')}</g>`;
};
/** A closed blob about a point, its edge wandering by `wobble` of its radius: a continent, a rug. */
const blob = (cx, cy, r, seed, wobble = 0.35, points = 11) => {
  const next = seeded(seed);
  const pts = Array.from({ length: points }, (_, i) => {
    const a = (i / points) * Math.PI * 2;
    const rr = r * (1 - wobble / 2 + next() * wobble);
    return [cx + Math.cos(a) * rr, cy + Math.sin(a) * rr * 0.8];
  });
  const mid = (a, b) => [(a[0] + b[0]) / 2, (a[1] + b[1]) / 2];
  let d = `M${f1(mid(pts[points - 1], pts[0])[0])} ${f1(mid(pts[points - 1], pts[0])[1])}`;
  for (let i = 0; i < points; i += 1) {
    const m = mid(pts[i], pts[(i + 1) % points]);
    d += ` Q${f1(pts[i][0])} ${f1(pts[i][1])} ${f1(m[0])} ${f1(m[1])}`;
  }
  return `${d}Z`;
};

// The galaxy, face on, its core up and to the left; the dive falls into a quiet gap between its arms.
const GALAXY_CORE = [300, 240];
function galaxyArms(seed, count, keep) {
  const next = seeded(seed);
  const g = gaussian(next);
  const out = [];
  for (let arm = 0; arm < 2; arm += 1) {
    for (let i = 0; i < count; i += 1) {
      const t = i / count;
      const a = t * 3.1 * Math.PI + arm * Math.PI;
      const r = 26 + t * 470;
      const p = [GALAXY_CORE[0] + Math.cos(a) * r + g() * (8 + t * 30), GALAXY_CORE[1] + Math.sin(a) * r * 0.62 + g() * (6 + t * 20)];
      if (keep(p, t, next)) out.push([p, t, next()]);
    }
  }
  return out;
}
const galaxyKeep = (p) => away(p, DC, 70) && p[0] > -10 && p[0] < DW + 10 && p[1] > -10 && p[1] < DH + 10;
function galaxy() {
  const arms = galaxyArms(31, 300, galaxyKeep);
  const dots = arms.map(([p, t, k]) => dot(p[0], p[1], 0.5 + k * 1.5 * (1 - t * 0.5), ` fill="${t < 0.25 ? '#fff1d0' : k > 0.7 ? '#bcd3ff' : '#e6ecff'}" fill-opacity="${(0.45 + k * 0.5).toFixed(2)}"`)).join('');
  return svg('<defs><radialGradient id="c"><stop offset="0" stop-color="#fff6e0"/><stop offset="0.18" stop-color="#ffd9a0" stop-opacity="0.65"/>'
    + '<stop offset="0.5" stop-color="#7c64ff" stop-opacity="0.16"/><stop offset="1" stop-color="#000" stop-opacity="0"/></radialGradient>'
    + '<radialGradient id="h"><stop offset="0" stop-color="#4a4aa8" stop-opacity="0.32"/><stop offset="1" stop-color="#000" stop-opacity="0"/></radialGradient></defs>'
    + starfield(32, 160, (p) => !away(p, DC, 60))
    + `<ellipse cx="${GALAXY_CORE[0]}" cy="${GALAXY_CORE[1]}" rx="520" ry="330" fill="url(#h)"/>`
    + `<circle cx="${GALAXY_CORE[0]}" cy="${GALAXY_CORE[1]}" r="190" fill="url(#c)"/>${dots}`, DW, DH);
}
/** What the galaxy lights when the knob reaches it: its star-forming knots, pink along the arms. */
const galaxyLights = () => tile(`<g fill="#fff">${galaxyArms(33, 60, (p, t) => galaxyKeep(p) && t > 0.2).map(([p, , k]) => dot(p[0], p[1], 1.6 + k * 2.6)).join('')}</g>`);

// A star and its planets, from above; the dive falls onto the third, in the middle (the planet itself is
// the next world's, drawn there a tenth of its size).
const SUN = [230, 360];
const ORBIT = Math.hypot(DC[0] - SUN[0], DC[1] - SUN[1]);
function system() {
  const next = seeded(41);
  const belt = [];
  for (let i = 0; i < 160; i += 1) {
    const a = next() * Math.PI * 2;
    const r = ORBIT + 55 + next() * 40;
    const p = [SUN[0] + Math.cos(a) * r, SUN[1] + Math.sin(a) * r];
    if (away(p, DC, 45)) belt.push(dot(p[0], p[1], 0.5 + next() * 0.8));
  }
  const orbits = [80, 150, ORBIT, 420, 560, 700].map((r, i) => `<circle cx="${SUN[0]}" cy="${SUN[1]}" r="${f1(r)}" fill="none" stroke="#7d93d6" stroke-opacity="${i === 2 ? 0.55 : 0.28}" stroke-width="${i === 2 ? 1.2 : 0.9}"${i > 3 ? ' stroke-dasharray="3 6"' : ''}/>`).join('');
  const planet = (r, deg, size, fill, ring = '') => { const [x, y] = on(SUN[0], SUN[1], r, deg); return `${ring ? `<ellipse cx="${f1(x)}" cy="${f1(y)}" rx="${size * 2.2}" ry="${size * 0.7}" fill="none" stroke="${ring}" stroke-width="1.2"/>` : ''}${dot(x, y, size, ` fill="${fill}"`)}`; };
  return svg('<defs><radialGradient id="s"><stop offset="0" stop-color="#fff8e1"/><stop offset="0.2" stop-color="#ffd36b" stop-opacity="0.7"/>'
    + '<stop offset="0.5" stop-color="#ff8a2a" stop-opacity="0.22"/><stop offset="1" stop-color="#000" stop-opacity="0"/></radialGradient></defs>'
    + starfield(42, 130, (p) => !away(p, DC, 50))
    + `${orbits}<g fill="#a2968a" fill-opacity="0.7">${belt.join('')}</g>`
    + planet(80, 205, 3, '#c9a27a') + planet(150, 35, 5, '#e0c48a') + planet(420, 140, 10, '#d8b38a', '#e8d2a8') + planet(560, 20, 7, '#8fb6d8') + planet(700, 100, 6, '#b9c7e8')
    + `<circle cx="${SUN[0]}" cy="${SUN[1]}" r="190" fill="url(#s)"/><circle cx="${SUN[0]}" cy="${SUN[1]}" r="36" fill="#fff6d8"/>`, DW, DH);
}
/** The star flares when the knob reaches it: a corona, and the planet's orbit lit. */
const systemLights = () => tile(`<g fill="#fff">${Array.from({ length: 18 }, (_, i) => {
  const a = (i / 18) * 360;
  const [x1, y1] = on(SUN[0], SUN[1], 40, a - 4);
  const [x2, y2] = on(SUN[0], SUN[1], 40, a + 4);
  const [x3, y3] = on(SUN[0], SUN[1], i % 2 ? 120 : 170, a);
  return `<path d="M${f1(x1)} ${f1(y1)} L${f1(x3)} ${f1(y3)} L${f1(x2)} ${f1(y2)}Z"/>`;
}).join('')}</g><circle cx="${SUN[0]}" cy="${SUN[1]}" r="${f1(ORBIT)}" fill="none" stroke="#fff" stroke-width="2.4"/>`);

// The planet, lit from its star on the left; the dive falls on a city on its night side.
const PLANET_R = 260;
const CONTINENTS = [[500, 330, 150, 51], [330, 210, 95, 52], [640, 480, 85, 53], [700, 190, 60, 54], [310, 450, 55, 55]];
function cityLights(seed, count) {
  const next = seeded(seed);
  const g = gaussian(next);
  const out = [];
  for (let i = 0; i < count; i += 1) {
    const [cx, cy, r] = CONTINENTS[i % CONTINENTS.length];
    const p = i % 3 === 0 ? [DC[0] + g() * 60, DC[1] + g() * 45] : [cx + g() * r * 0.5, cy + g() * r * 0.4];
    if (Math.hypot(p[0] - DC[0], p[1] - DC[1]) < PLANET_R - 12 && !inInner(p, 2) && p[0] > 330) out.push(dot(p[0], p[1], 0.6 + next() * 0.9));
  }
  return out.join('');
}
function planet() {
  const [cx, cy] = DC;
  return svg(`<defs><clipPath id="p"><circle cx="${cx}" cy="${cy}" r="${PLANET_R}"/></clipPath>`
    + `<linearGradient id="d" x1="${cx - PLANET_R}" y1="0" x2="${cx + PLANET_R}" y2="0" gradientUnits="userSpaceOnUse"><stop offset="0" stop-color="#7fb4e6"/><stop offset="0.16" stop-color="#2d6296"/>`
    + '<stop offset="0.3" stop-color="#11294b"/><stop offset="0.42" stop-color="#091630"/><stop offset="1" stop-color="#050b18"/></linearGradient>'
    + '<filter id="b"><feGaussianBlur stdDeviation="5"/></filter></defs>'
    + starfield(61, 90, (p) => Math.hypot(p[0] - cx, p[1] - cy) < PLANET_R + 6)
    + `<circle cx="${cx}" cy="${cy}" r="${PLANET_R + 4}" fill="none" stroke="#6fb6ff" stroke-width="8" stroke-opacity="0.45" filter="url(#b)"/>`
    + `<circle cx="${cx}" cy="${cy}" r="${PLANET_R}" fill="url(#d)"/>`
    + `<g clip-path="url(#p)"><g fill="#16261d" fill-opacity="0.7">${CONTINENTS.map(([x, y, r, s]) => `<path d="${blob(x, y, r, s)}"/>`).join('')}</g>`
    + `<path d="M${cx - 250} ${cy - 120} q120 -40 200 10 t200 0" fill="none" stroke="#fff" stroke-opacity="0.12" stroke-width="14"/>`
    + `<g fill="#ffb54d" fill-opacity="0.85">${cityLights(62, 260)}</g></g>`, DW, DH);
}
/** The planet answers: every city on it lit, and an aurora over its pole. */
const planetLights = () => tile(`<g fill="#fff">${cityLights(63, 420)}</g><path d="M${DC[0] - 150} ${DC[1] - 205} q150 -60 300 0" fill="none" stroke="#fff" stroke-width="7" stroke-linecap="round"/>`);

// A city at night, from above: streets lit, roofs dark, a river and a park; in the middle a roof with a
// lit skylight, which is the next world, the room under it.
function cityBlocks(seed, each) {
  const next = seeded(seed);
  const out = [];
  for (let x = 0; x < DW; x += 90) {
    for (let y = 0; y < DH; y += 70) {
      const cell = [x + 9, y + 9, 72, 52];
      if (cell[0] < INNER[0] + INNER[2] + 70 && cell[0] + cell[2] > INNER[0] - 70 && cell[1] < INNER[1] + INNER[3] + 50 && cell[1] + cell[3] > INNER[1] - 50) continue;
      each(cell, next, out);
    }
  }
  return out.join('');
}
function city() {
  const roofs = cityBlocks(71, ([x, y, w, h], next, out) => {
    const n = 1 + Math.floor(next() * 3);
    for (let i = 0; i < n; i += 1) {
      const bw = w * (0.35 + next() * 0.6);
      const bh = h * (0.35 + next() * 0.6);
      const bx = x + next() * (w - bw);
      const by = y + next() * (h - bh);
      const shade = ['#141b2e', '#19223a', '#10172a', '#1d2640'][Math.floor(next() * 4)];
      out.push(`<rect x="${f1(bx)}" y="${f1(by)}" width="${f1(bw)}" height="${f1(bh)}" fill="${shade}" stroke="#0a0f1d"/>`);
      if (next() > 0.55) out.push(dot(bx + bw / 2, by + bh / 2, 1.2, ' fill="#ffd27a"'));
    }
  });
  const streets = [];
  for (let x = 0; x <= DW; x += 90) streets.push(`M${x} 0V${DH}`);
  for (let y = 0; y <= DH; y += 70) streets.push(`M0 ${y}H${DW}`);
  const [ix, iy, iw, ih] = INNER;
  return svg('<defs><filter id="f" x="-10%" y="-10%" width="120%" height="120%"><feGaussianBlur stdDeviation="16"/></filter>'
    + `<mask id="m"><rect x="34" y="34" width="${DW - 68}" height="${DH - 68}" fill="#fff" filter="url(#f)"/></mask></defs>`
    + `<g mask="url(#m)"><rect width="${DW}" height="${DH}" fill="#070b18"/>`
    + `<path d="${streets.join('')}" stroke="#1a2238" stroke-width="12"/>`
    + `<path d="M-20 120 C200 60 320 210 520 140 S860 40 1020 110" fill="none" stroke="#0b1a33" stroke-width="46"/>`
    + '<rect x="729" y="429" width="162" height="122" fill="#0d1d16"/>'
    + `<path d="${streets.join('')}" stroke="#ffb347" stroke-width="1.6" stroke-dasharray="2 9" stroke-opacity="0.9"/>${roofs}`
    + `<rect x="${ix - 60}" y="${iy - 45}" width="${iw + 120}" height="${ih + 90}" fill="#1c2238" stroke="#2b3550" stroke-width="5"/>`
    + `<rect x="${ix - 5}" y="${iy - 5}" width="${iw + 10}" height="${ih + 10}" fill="#0d0f15"/>`
    + `<rect x="${ix}" y="${iy}" width="${iw}" height="${ih}" fill="#ffcf8a"/></g>`, DW, DH);
}
/** The city answers: every window lit, and the avenues full of cars. */
const cityLightsLayer = () => tile(`<g fill="#fff">${cityBlocks(72, ([x, y, w, h], next, out) => {
  for (let i = 0; i < 5; i += 1) out.push(`<rect x="${f1(x + next() * (w - 4))}" y="${f1(y + next() * (h - 3))}" width="3" height="2"/>`);
})}</g><path d="${[180, 360, 630, 810].map((x) => `M${x} 0V${DH}`).join('')}" stroke="#fff" stroke-width="3" stroke-dasharray="4 14"/>`);

// A studio from above, through the skylight: a desk, a synth on it whose face is the middle tenth (the
// next world), speakers, a laptop, a lamp, a mug, headphones, a plant.
function room() {
  const [ix, iy, iw, ih] = INNER;
  const planks = Array.from({ length: 26 }, (_, i) => `M${i * 40} 0V${DH}`).join('');
  const next = seeded(81);
  const ends = Array.from({ length: 60 }, () => { const x = Math.floor(next() * 25) * 40; const y = next() * DH; return `M${x} ${f1(y)}h40`; }).join('');
  return svg('<defs><radialGradient id="l"><stop offset="0" stop-color="#ffe6b0" stop-opacity="0.55"/><stop offset="1" stop-color="#ffe6b0" stop-opacity="0"/></radialGradient></defs>'
    + `<rect width="${DW}" height="${DH}" fill="#3b2416"/><path d="${planks}${ends}" stroke="#2c1a10" stroke-width="1.5"/>`
    + `<path d="${blob(500, 330, 330, 82, 0.12, 16)}" fill="#4a1f2e"/><path d="${blob(500, 330, 300, 82, 0.12, 16)}" fill="none" stroke="#7a3a52" stroke-width="6"/>`
    + '<rect x="290" y="215" width="420" height="200" rx="8" fill="#6b4a2f" stroke="#4a321f" stroke-width="3"/>'
    + `<path d="M300 240 h400 M300 300 h400 M300 372 h400" stroke="#5c3f27" stroke-width="1.4"/>`
    + '<rect x="300" y="236" width="88" height="128" rx="6" fill="#17171a"/><circle cx="344" cy="275" r="15" fill="#2a2a2e" stroke="#444" stroke-width="2"/><circle cx="344" cy="330" r="24" fill="#2a2a2e" stroke="#444" stroke-width="2"/>'
    + '<rect x="612" y="236" width="88" height="128" rx="6" fill="#17171a"/><circle cx="656" cy="275" r="15" fill="#2a2a2e" stroke="#444" stroke-width="2"/><circle cx="656" cy="330" r="24" fill="#2a2a2e" stroke="#444" stroke-width="2"/>'
    + `<rect x="${ix + 5}" y="228" width="${iw - 10}" height="40" rx="3" fill="#202228"/><rect x="${ix + 11}" y="233" width="${iw - 22}" height="30" fill="#3a6c9a"/>`
    + `<path d="M${ix + iw / 2} 268 C${ix + 70} 270 ${ix + 80} ${iy - 6} ${ix + 60} ${iy - 6}" fill="none" stroke="#111" stroke-width="2"/>`
    + `<rect x="${ix - 14}" y="${iy - 12}" width="14" height="${ih + 24}" rx="2" fill="#8a5a32"/><rect x="${ix + iw}" y="${iy - 12}" width="14" height="${ih + 24}" rx="2" fill="#8a5a32"/>`
    + `<rect x="${ix}" y="${iy - 12}" width="${iw}" height="12" fill="#2a2b30"/><rect x="${ix}" y="${iy + ih}" width="${iw}" height="12" fill="#2a2b30"/>`
    + `<rect x="${ix}" y="${iy}" width="${iw}" height="${ih}" fill="#1c1d21"/>`
    + `<g fill="#55585f">${Array.from({ length: 18 }, (_, i) => dot(ix + 10 + (i % 9) * 10, iy + 12 + Math.floor(i / 9) * 14, 2.2)).join('')}</g>`
    + `<rect x="${ix + 4}" y="${iy + ih - 18}" width="${iw - 8}" height="14" fill="#e9e6df"/>`
    + '<circle cx="652" cy="392" r="15" fill="#d8d2c8"/><circle cx="652" cy="392" r="10" fill="#3a2414"/>'
    + '<path d="M330 390 a30 30 0 0 1 60 0" fill="none" stroke="#111" stroke-width="7"/><rect x="322" y="386" width="14" height="20" rx="5" fill="#222"/><rect x="384" y="386" width="14" height="20" rx="5" fill="#222"/>'
    + '<rect x="450" y="430" width="100" height="84" rx="16" fill="#26262b"/>'
    + '<circle cx="770" cy="205" r="80" fill="url(#l)"/><circle cx="770" cy="205" r="22" fill="#e6d9b8" stroke="#bba878" stroke-width="3"/>'
    + `<g fill="#2f5a2a">${[[840, 120, 26], [866, 150, 20], [820, 160, 22], [850, 100, 16]].map(([x, y, r]) => dot(x, y, r)).join('')}</g>`, DW, DH);
}
/** The room answers: the lamp up, a strip of light round the desk, the speakers' rings. */
const roomLights = () => tile('<g fill="none" stroke="#fff"><rect x="284" y="209" width="432" height="212" rx="12" stroke-width="5"/>'
  + '<circle cx="344" cy="330" r="30" stroke-width="3"/><circle cx="656" cy="330" r="30" stroke-width="3"/></g>'
  + '<circle cx="770" cy="205" r="60" fill="#fff" fill-opacity="0.6"/>');

// The synth's face, from above: sections of small knobs, faders, keys with lamps, a screen, the keyboard
// along the bottom, and in the middle tenth the master knob's socket, its scale and its name, printed
// small enough to be read only from close by.
const MASTER = [DC[0] + (KNOB_AT[0] - DC[0]) / STEP, DC[1] + (KNOB_AT[1] - DC[1]) / STEP];
const SYNTH_KNOBS = [
  ['OSC 1', 40, 40, [['WAVE', 0.2], ['TUNE', 0.5], ['PW', 0.7], ['LEVEL', 0.8]]],
  ['OSC 2', 40, 190, [['WAVE', 0.6], ['TUNE', 0.45], ['DETUNE', 0.55], ['LEVEL', 0.6]]],
  ['FILTER', 600, 40, [['CUTOFF', 0.65], ['RES', 0.3], ['ENV', 0.5], ['KEY', 0.2]]],
  ['ENVELOPE', 600, 190, [['ATTACK', 0.1], ['DECAY', 0.4], ['SUSTAIN', 0.7], ['RELEASE', 0.35]]],
];
/** The keys with lamps along the front, left of the master section. */
const SYNTH_KEYS = [40, 110, 180, 250, 320];
const synthKnob = (x, y, r, v) => {
  const [px, py] = on(x, y, r * 0.75, -135 + v * 270);
  return `<circle cx="${x}" cy="${y}" r="${r}" fill="#2a2b31" stroke="#55585f" stroke-width="1.4"/><path d="M${x} ${y}L${f1(px)} ${f1(py)}" stroke="#eee" stroke-width="1.6"/>`
    + `<path d="${arc(x, y, r + 4, -135, 135)}" fill="none" stroke="#6b6f78" stroke-width="0.8"/>`;
};
function synth() {
  const sections = SYNTH_KNOBS.map(([name, x, y, knobs]) => `<rect x="${x}" y="${y}" width="360" height="130" rx="6" fill="none" stroke="#33363e" stroke-width="1.5"/>`
    + `<text x="${x + 12}" y="${y + 18}" font-family="monospace" font-size="11" letter-spacing="2" fill="#9aa0aa">${name}</text>`
    + knobs.map(([label, v], i) => synthKnob(x + 50 + i * 86, y + 66, 20, v) + `<text x="${x + 50 + i * 86}" y="${y + 112}" font-family="monospace" font-size="9" text-anchor="middle" fill="#8a909a">${label}</text>`).join('')).join('');
  const faders = Array.from({ length: 4 }, (_, i) => { const x = 446 + i * 36; const v = [0.3, 0.7, 0.5, 0.85][i]; return `<rect x="${x - 2}" y="50" width="4" height="150" fill="#0c0d10"/><rect x="${x - 10}" y="${f1(50 + (1 - v) * 140)}" width="20" height="12" rx="2" fill="#c9ccd3"/>`; }).join('');
  const keys = SYNTH_KEYS.map((x) => `<rect x="${x}" y="362" width="50" height="26" rx="3" fill="#2a2b31" stroke="#45484f"/><circle cx="${x + 25}" cy="352" r="3" fill="#3a0f12"/>`).join('');
  const whites = Array.from({ length: 36 }, (_, i) => `<rect x="${f1(i * (DW / 36))}" y="430" width="${f1(DW / 36 - 1.5)}" height="210" fill="#eceae4"/>`).join('');
  const blacks = Array.from({ length: 36 }, (_, i) => ([0, 1, 3, 4, 5].includes(i % 7) && i < 35 ? `<rect x="${f1((i + 1) * (DW / 36) - 9)}" y="430" width="18" height="130" fill="#141414"/>` : '')).join('');
  const [mx, my] = MASTER;
  const ticks = Array.from({ length: 11 }, (_, i) => {
    const a = -135 + i * 27;
    const [x1, y1] = on(mx, my, 18, a);
    const [x2, y2] = on(mx, my, i % 5 === 0 ? 21.5 : 20.5, a);
    const [tx, ty] = on(mx, my, 24.5, a);
    return `<path d="M${f1(x1)} ${f1(y1)}L${f1(x2)} ${f1(y2)}"/><text x="${f1(tx)}" y="${f1(ty + 0.9)}" stroke="none" fill="#c9ccd3" font-size="2.6" text-anchor="middle" font-family="monospace">${i}</text>`;
  }).join('');
  const [ix, iy, iw, ih] = INNER;
  return svg('<defs><linearGradient id="g" x1="0" y1="0" x2="0" y2="1"><stop offset="0" stop-color="#202127"/><stop offset="1" stop-color="#15161a"/></linearGradient></defs>'
    + `<rect width="${DW}" height="${DH}" fill="url(#g)"/>${sections}${faders}${keys}`
    + `<rect x="${ix - 12}" y="${iy - 26}" width="${iw + 24}" height="${ih + 38}" rx="6" fill="none" stroke="#33363e" stroke-width="1.5"/>`
    + `<text x="${DC[0]}" y="${iy - 12}" font-family="monospace" font-size="11" letter-spacing="2" text-anchor="middle" fill="#9aa0aa">MASTER</text>`
    + `<rect x="610" y="340" width="220" height="60" rx="4" fill="#0b1c14" stroke="#33363e"/><text x="720" y="376" font-family="monospace" font-size="14" letter-spacing="2" text-anchor="middle" fill="#3f8f5a">PATCH 042</text>`
    + `${whites}${blacks}<rect x="0" y="424" width="${DW}" height="8" fill="#0c0d10"/>`
    + `<text x="${ix + 7}" y="${my + 1.4}" font-family="monospace" font-size="4.2" letter-spacing="0.6" fill="#c9ccd3">OUTPUT</text>`
    + `<circle cx="${f1(mx)}" cy="${my}" r="16.5" fill="#0d0d0f" stroke="#5a5d66" stroke-width="0.6"/>`
    + `<g stroke="#c9ccd3" stroke-width="0.45">${ticks}</g>`, DW, DH);
}
/** The synth answers first: its lamps, its screen, the keys backlit. */
const synthLights = () => tile(`<g fill="#fff">${SYNTH_KEYS.map((x) => dot(x + 25, 352, 4)).join('')}`
  + '<rect x="614" y="344" width="212" height="52" rx="3" fill-opacity="0.5"/>'
  + `${SYNTH_KNOBS.map(([, x, y]) => `<rect x="${x}" y="${y}" width="360" height="3"/>`).join('')}</g>`);

const WORLDS = [
  ['Galaxy', 'A GALAXY', galaxy, galaxyLights, 'FFFF8AD8', 'x 1'],
  ['System', 'A STAR', system, systemLights, 'FFFFC94D', 'x 10'],
  ['Planet', 'A WORLD', planet, planetLights, 'FFFFD27A', 'x 100'],
  ['City', 'A CITY', city, cityLightsLayer, 'FFFFF0C8', 'x 1,000'],
  ['Room', 'A ROOM', room, roomLights, 'FFFF5FD2', 'x 10,000'],
  ['Synth', 'AN INSTRUMENT', synth, synthLights, 'FFFF3B3B', 'x 100,000'],
];
const NAME_EFFECTS = ['fan', 'typewriter', 'wipe', 'reel', 'typewriter', 'wipe', 'fan'];

/**
 * A world's frames over the whole dive: `at` is how far down (0 to 1), `p` the same in worlds. The
 * world `k` is as drawn at `p = k`, ten times smaller a world before, ten times larger a world after;
 * it shows from a hundredth of its size (fading in over the first part of that), and once the next world
 * fills the panel it is gone. The camera's roll turns every world alike, about the middle; a control
 * whose middle is not the panel's (the knob) also moves, as a point of its world would.
 */
export function diveFrames(k, { centre = DC, last = false } = {}) {
  const from = Math.max(0, k - 2);
  const until = Math.min(LEVELS, k + 1);
  const out = [];
  const pose = (p) => {
    const s = STEP ** (p - k);
    const roll = ROLL * (LEVELS - p);
    const a = (roll * Math.PI) / 180;
    const [dx, dy] = [centre[0] - DC[0], centre[1] - DC[1]];
    const x = DC[0] + s * (dx * Math.cos(a) - dy * Math.sin(a)) - centre[0];
    const y = DC[1] + s * (dx * Math.sin(a) + dy * Math.cos(a)) - centre[1];
    const fade = Math.min(1, Math.max(0, (p - (k - 2)) / 0.25));
    return { scale: r5(s), rotate: r3(roll), ...(dx || dy ? { x: r1(x), y: r1(y) } : {}), opacity: k < 2 ? 1 : r3(fade) };
  };
  if (from > 0) out.push({ at: 0, ...pose(from), opacity: 0 });
  for (let i = Math.round(from * PER_DECADE); i <= Math.round(until * PER_DECADE); i += 1) {
    const p = i / PER_DECADE;
    out.push({ at: r5(p / LEVELS), ...pose(p) });
  }
  if (!last && until < LEVELS) out.push({ at: r5(until / LEVELS + 0.0005), ...pose(until), opacity: 0 }, { at: 1, ...pose(until), opacity: 0 });
  return out;
}

export const DEEP_SCRIPT = `// The answer: how far up the knob reaches. Its scene (a scene on its value) lights each world in
// turn, from the synth it sits on to the galaxy; this names, on the screen under it, the furthest.
var REACH = [[0.06, 'SYNTH WAKES'], [0.2, 'ROOM ANSWERS'], [0.36, 'CITY ANSWERS'], [0.52, 'WORLD ANSWERS'], [0.68, 'STAR ANSWERS'], [0.84, 'GALAXY ANSWERS'], [0.98, 'ALL OF IT']];
var said = '';
function say(words) { if (words !== said) { said = words; ce.components.lcd.text('Answer', 2, words); } }
watch('Knob', function (v) {
  var words = 'TURN ME';
  for (var i = 0; i < REACH.length; i += 1) if (v >= REACH[i][0]) words = REACH[i][1];
  say(words);
});
// At the bottom of the dive (the scene's last marker, passed going down).
defineAction('bottom', function () { if (!said || said === 'TURN ME') say('TURN ME'); });
say('TURN ME');
`;

function deepZoom() {
  const f = showpiece('deep-zoom', 'Deep Zoom', { bg: 'FF02030A', width: DW, height: DH, set: DSET });
  const carried = new Map();

  // The worlds, outermost first: each a picture the size of the panel, with what lights it when the
  // knob reaches it as a pattern over it (a pattern's opacity is a place a scene can move apart from
  // the control's, so the dive and the answer never share one).
  for (const [name, , draw, lights, tint] of WORLDS) {
    const world = picture(f.label(name, '', 0, 0, DW, DH), draw(), 'fill');
    pattern(world, { src: lights(), tint, opacity: 100, repeat: 'both', scale: 1, speed: 0 });
  }

  // What is written over the view: the world's name at the top, the magnification and a depth gauge
  // at the bottom left, the title as it opens.
  WORLDS.forEach(([name, words]) => f.label(`${name}Name`, words, 250, 22, 500, 40, { size: 26, colour: 'FFE9F0FF', spacing: 9 }));
  f.label('KnobName', 'ONE KNOB', 250, 22, 500, 40, { size: 26, colour: 'FFE9F0FF', spacing: 9 });
  WORLDS.forEach(([name, , , , , mag]) => f.label(`${name}Mag`, mag, 58, 590, 240, 28, { size: 20, colour: 'FF9FE6FF', family: 'JetBrains Mono', weight: 600, align: 'left' }));
  f.label('KnobMag', 'x 1,000,000', 58, 590, 240, 28, { size: 20, colour: 'FF9FE6FF', family: 'JetBrains Mono', weight: 600, align: 'left' });
  f.label('DepthName', 'MAGNIFIED', 58, 570, 200, 16, { size: 10, colour: 'FF5F8FA8', family: 'JetBrains Mono', weight: 600, spacing: 3, align: 'left' });
  const depth = f.add('Meter', 'Depth', 24, 400, 22, 214);
  depth._children.Core.controlSetId = 'graphite';
  Object.assign(depth._children.Meter, { orientation: 'vertical', value: 0, segments: 24, segmentGap: 2, trackColour: 'FF0B1320',
    zones: [{ from: 0, colour: 'FF3FD2FF' }, { from: 0.5, colour: 'FFB48CFF' }, { from: 0.83, colour: 'FFFF5FD2' }] });
  glow(f.label('Title', 'DEEP ZOOM', 0, 250, DW, 90, { size: 72, colour: 'FFF2F6FF', spacing: 22 }), 'FF6F8CFF', 24);
  f.label('Subtitle', 'ONE MILLION TIMES CLOSER', 0, 336, DW, 24, { size: 14, colour: 'FF9FB4E6', family: 'JetBrains Mono', weight: 500, spacing: 6 });
  f.label('Hint', 'SCROLL UP TO DIVE  ·  TURN WHAT YOU FIND', 0, 380, DW, 20, { size: 12, colour: 'FF7F8FB8', family: 'JetBrains Mono', weight: 500, spacing: 3 });
  const bottomHint = f.label('BottomHint', 'turn it  ·  scroll beside it to rise', 58, 470, 420, 18, { size: 12, colour: 'FFA8B0C0', family: 'JetBrains Mono', weight: 400, align: 'left' });
  bottomHint._children.Transform.opacity = 0;
  const answer = f.add('LcdDisplay', 'Answer', 592, 566, 256, 60);
  onPalette(answer, 'amber');
  Object.assign(answer._children.Display, { rows: 2, cols: 16, lines: ['OUTPUT {value}', 'TURN ME'], valuePrecision: 2, changeEffect: 'roll' });
  answer._children.Transform.opacity = 0;
  // Black over everything as it opens, under the wheel's surface and the knob; clear on the canvas.
  f.label('Curtain', '', 0, 0, DW, DH, { fill: 'FF000000' })._children.Transform.opacity = 0;

  // Where the wheel is heard: the whole panel, under the knob only, which takes the wheel itself.
  f.label('WheelTouch', '', 0, 0, DW, DH);
  const knob = f.add('Knob', 'Knob', KNOB_AT[0] - KNOB_SIZE / 2, KNOB_AT[1] - KNOB_SIZE / 2, KNOB_SIZE, KNOB_SIZE,
    { Behavior: { min: 0, max: 1, step: 0.01, precision: 2, defaultValue: 0, defaultCurrentValue: 0 }, Mouse: { dragMode: 'vertical' } });
  answer._children.Display.valueSourceId = knob._children.Core.id;
  wear(knob, ['ce:knob:number-stream', 'ce:knob:glow'], carried, DSET);

  // --- Scene 1, Opening: as it opens ------------------------------------------------------------------
  f.clip('Curtain', 'Transform', 0, frames([{ at: 0, opacity: 1 }, { at: 1, opacity: 0 }], { easing: 'inOutQuad' }), 1400);
  f.clip('Title', 'Text', 400, text('fan', 'in', { stagger: 80, duration: 560 }), 1200);
  f.clip('Title', 'Text', 1700, text('shimmer', 'in', { colour: 'FFFFFFFF', stagger: 50, duration: 420 }), 900);
  f.clip('Subtitle', 'Text', 1200, text('typewriter', 'in', { stagger: 30, duration: 120 }), 900);
  f.clip('Hint', 'Text', 2000, text('wipe', 'in', { stagger: 16, duration: 240 }), 900);

  // --- Scene 2, Dive: the wheel is its playhead ----------------------------------------------------------
  const dive = 1;
  const along = (name, list) => f.clip(name, 'Transform', 0, frames(list), DIVE, dive);
  const at = (p) => r5(p / LEVELS);
  WORLDS.forEach(([name], k) => along(name, diveFrames(k, { last: k === LEVELS - 1 })));
  along('Knob', diveFrames(LEVELS, { centre: KNOB_AT, last: true }));
  // Each world's name as it arrives (its letters played by the wheel too, backwards on the way up), and
  // its magnification; the last stay.
  [...WORLDS.map(([name]) => name), 'Knob'].forEach((name, k) => {
    const end = k === LEVELS;
    along(`${name}Name`, [{ at: 0, opacity: 0 }, { at: at(Math.max(0.001, k - 0.3)), opacity: 0 }, { at: at(Math.max(0.002, k - 0.05)), opacity: 1 },
      ...(end ? [{ at: 1, opacity: 1 }] : [{ at: at(k + 0.55), opacity: 1 }, { at: at(k + 0.75), opacity: 0 }, { at: 1, opacity: 0 }])]);
    // Inside the dive: a clip past its end stretches the scene, and then the wheel's end is past the gauge's.
    const from = Math.round(Math.max(0, k - 0.3) * 1000);
    f.clip(`${name}Name`, 'Text', from, text(NAME_EFFECTS[k], 'in', { stagger: 40, duration: 220 }), Math.min(350, DIVE - from), dive);
    along(`${name}Mag`, [{ at: 0, opacity: k === 0 ? 1 : 0 }, ...(k === 0 ? [] : [{ at: at(k - 0.5), opacity: 0 }, { at: at(k - 0.4), opacity: 1 }]),
      ...(end ? [{ at: 1, opacity: 1 }] : [{ at: at(k + 0.4), opacity: 1 }, { at: at(k + 0.5), opacity: 0 }, { at: 1, opacity: 0 }])]);
  });
  // The gauge fills over the dive, and stays full at the bottom, where the wheel holds the scene at its end.
  f.clip('Depth', 'Value', 0, { kind: 'value', easing: 'linear', frames: [{ at: 0, value: 0 }, { at: 1, value: 1 }] }, DIVE, dive);
  along('Title', [{ at: 0, opacity: 1, scale: 1 }, { at: at(0.35), opacity: 0, scale: 1.6 }, { at: 1, opacity: 0, scale: 1.6 }]);
  along('Subtitle', [{ at: 0, opacity: 1, y: 0 }, { at: at(0.25), opacity: 0, y: 30 }, { at: 1, opacity: 0, y: 30 }]);
  along('Hint', [{ at: 0, opacity: 1, y: 0 }, { at: at(0.2), opacity: 0, y: 40 }, { at: 1, opacity: 0, y: 40 }]);
  along('BottomHint', [{ at: 0, opacity: 0 }, { at: at(5.8), opacity: 0 }, { at: 1, opacity: 1 }]);
  along('Answer', [{ at: 0, opacity: 0, y: 20 }, { at: at(5.5), opacity: 0, y: 20 }, { at: at(5.9), opacity: 1, y: 0 }, { at: 1, opacity: 1, y: 0 }]);

  // --- Scene 3, Answer: the knob's value is its playhead; the light climbs, world by world -------------
  const reply = 2;
  [...WORLDS].reverse().forEach(([name], i) => {
    const from = 0.06 + i * 0.155;
    f.clip(name, `Patterns.${patternNames(f.controlById(f.ids[name]))[0]}`, 0,
      frames([{ at: 0, opacity: 0 }, { at: r3(from), opacity: 0 }, { at: r3(Math.min(1, from + 0.16)), opacity: 1 }, { at: 1, opacity: 1 }]), 1000, reply);
  });

  f.script('DeepZoom', DEEP_SCRIPT);
  const panel = f.scenes([
    { name: 'Opening', length: 3000, loop: false },
    { name: 'Dive', length: DIVE, trigger: { type: 'script' }, loop: false, clock: { source: 'wheel', control: 'WheelTouch', span: NOTCHES, follow: 'fluid' },
      markers: [{ at: DIVE, action: 'bottom' }] },
    { name: 'Answer', length: 1000, trigger: { type: 'script' }, loop: false, clock: { source: 'value', control: 'Knob', follow: 'smooth' } },
  ]);
  panel.animationPresets = [...carried.values()];
  return panel;
}

// --- Storm ------------------------------------------------------------------------------------------

const SW = 1000;
const SH = 640;
const SSET = 'graphite';
const SEA = 300;
const DASH_TOP = 470;
/** The rain: this many drops by default, dealt in turn to eight sheets the RAIN fader lets in one by one. */
export const STORM_DROPS = 300;
const SHEETS = 8;
/** A sheet is wider and taller than the view, so that leaning 18 degrees either way it still covers it. */
const SHEET = Object.freeze({ x: -250, y: -250, w: 1500, h: 900, lean: 18 });
/** One loop of the rain: a far drop falls twice in it, a near one four times. */
const RAIN_LOOP = 2400;
const SPLASHES = 24;
/** The shapes of the storm, for the tests. */
export const STORM_SHAPE = Object.freeze({ SW, SH, SEA, DASH_TOP, SHEETS, SHEET, RAIN_LOOP, SPLASHES });

// A pattern's source refuses ( ) and ' (patternLayers.js DATA_IMAGE); escaped they mean the same.
const patternTile = (body, w, h) => svg(body, w, h).replace(/[()']/g, (c) => `%${c.charCodeAt(0).toString(16).toUpperCase()}`);
const CLOUD_TILE = (seed, w, h, count, rmin, rmax) => {
  const next = seeded(seed);
  const blobs = Array.from({ length: count }, () => {
    const cx = next() * w;
    const cy = h * (0.35 + next() * 0.4);
    const rx = rmin + next() * (rmax - rmin);
    return `<ellipse cx="${f1(cx)}" cy="${f1(cy)}" rx="${f1(rx)}" ry="${f1(rx * (0.35 + next() * 0.2))}" fill-opacity="${(0.35 + next() * 0.45).toFixed(2)}"/>`;
  });
  // Each blob again a tile's width to each side, so the tile joins its neighbours without a seam.
  const wrapped = blobs.map((b) => `${b}<g transform="translate(${-w} 0)">${b}</g><g transform="translate(${w} 0)">${b}</g>`).join('');
  return patternTile(`<defs><filter id="b" x="-20%" y="-50%" width="140%" height="200%"><feGaussianBlur stdDeviation="${f1(rmin / 3)}"/></filter></defs><g fill="#fff" filter="url(#b)">${wrapped}</g>`, w, h);
};
const CREST_TILE = patternTile('<path d="M4 10 Q14 4 24 10 M40 18 Q48 13 56 18" fill="none" stroke="#fff" stroke-width="1.4" stroke-linecap="round"/>', 64, 24);
const FOAM_TILE = patternTile('<path d="M6 6 h10 M30 14 h7 M46 4 h12 M18 20 h6" stroke="#fff" stroke-width="2" stroke-linecap="round"/>', 64, 24);
const CLIFFS = svg('<polygon points="0,170 40,120 70,128 96,80 150,72 180,40 260,34 300,58 340,52 380,70 380,170" fill="#06090d"/>'
  + '<polyline points="0,170 40,120 70,128 96,80 150,72 180,40 260,34 300,58 340,52 380,70" fill="none" stroke="#1c2a36" stroke-width="2"/>', 380, 170);
const TOWER = svg('<polygon points="16,100 22,18 38,18 44,100" fill="#d9dde3"/>'
  + '<polygon points="19,74 41,74 42,86 18,86" fill="#a3262e"/><polygon points="20,44 40,44 41,56 19,56" fill="#a3262e"/>'
  + '<rect x="18" y="6" width="24" height="12" fill="#ffe9a8"/><polygon points="14,6 30,-4 46,6" fill="#2a2f36"/><rect x="14" y="17" width="32" height="3" fill="#2a2f36"/>', 60, 100);
const BEAM = svg('<defs><linearGradient id="g" x1="1" y1="0" x2="0" y2="0"><stop offset="0" stop-color="#fff6c8" stop-opacity="0.75"/><stop offset="1" stop-color="#fff6c8" stop-opacity="0"/></linearGradient></defs>'
  + '<polygon points="300,46 0,0 0,92" fill="url(#g)"/>', 600, 92);
const HEADLAND = svg('<path d="M0 60 Q60 20 140 26 Q220 30 300 64 Q340 84 360 140 L0 140 Z" fill="#05080b"/>', 360, 140);
/**
 * A pine, its foot the foot of its box: the Gust's clip turns it about there (`origin`). Before a clip
 * could name an origin, each pine was drawn in the top half of a box twice its height, so that its
 * foot was the middle the clip turned it about.
 */
const PINE = (h) => svg(`<rect x="27" y="${h - 14}" width="6" height="14" fill="#04070a"/>`
  + [0, 1, 2, 3].map((k) => { const top = k * h * 0.2; const w = 12 + k * 7; return `<polygon points="30,${f1(top)} ${30 + w},${f1(top + h * 0.34)} ${30 - w},${f1(top + h * 0.34)}" fill="#04070a"/>`; }).join(''), 60, h);
const bolt = (seed) => {
  const next = seeded(seed);
  const points = [[70, 0]];
  for (let y = 18; y < 270; y += 14 + next() * 14) points.push([f1(70 + (next() - 0.5) * 60), f1(y)]);
  points.push([f1(70 + (next() - 0.5) * 30), 270]);
  const fork = points.slice(4, 7).map(([x, y], i) => [f1(x + (i + 1) * (next() > 0.5 ? 16 : -16)), f1(y + i * 12)]);
  const line = (list, w) => `<polyline points="${list.map((p) => p.join(',')).join(' ')}" fill="none" stroke="#f4f8ff" stroke-width="${w}" stroke-linejoin="round" stroke-linecap="round"/>`;
  return svg(line(points, 3) + line([points[3], ...fork], 1.6), 140, 270);
};
const SPLASH = svg('<ellipse cx="12" cy="4" rx="10" ry="3" fill="none" stroke="#cfe3f5" stroke-width="1.3"/>', 24, 8);

/**
 * Where a drop is down its fall over one loop of the rain: falling `cycles` times from `top` to
 * `bottom`, `phase` of the way through its first at the loop's start, jumping back to the top where
 * it reaches the bottom (it is off the view at both).
 */
export function fallFrames(cycles, phase, top, bottom) {
  const at = (u) => r1(top + (bottom - top) * u);
  const list = [{ at: 0, y: at(phase) }];
  for (let k = 1; k <= cycles; k += 1) {
    const wrap = (k - phase) / cycles;
    if (wrap <= 0 || wrap >= 1) continue;
    list.push({ at: r5(wrap), y: at(1) }, { at: r5(Math.min(0.99999, wrap + 0.0004)), y: at(0) });
  }
  list.push({ at: 1, y: at(phase) });
  return list;
}

export const STORM_SCRIPT = `// The weather station. The RAIN fader is the storm: a scene on its value brings the clouds over,
// darkens the sky, roughens the sea and lets the rain in a sheet at a time. This reads the rest.
// The wind is the pointer's speed across the sky: a sweep turns the WIND knob, whose value is the
// scene that leans the rain and the pines; when the sweeps stop, it eases back to the storm's own.
// A click on the sky strikes lightning there; the thunder comes as late as the strike is far.
var wind = 0;
var lastX = null;
var lastAt = 0;
var settle = '';
var rain = 0;
var gauge = 0;
var strikes = 0;
var rolled = false;
var BEAUFORT = [[1, 'CALM'], [12, 'LIGHT'], [29, 'BREEZE'], [50, 'STRONG'], [62, 'GALE'], [89, 'STORM'], [118, 'HURRICANE']];
function clamp(v, lo, hi) { return Math.max(lo, Math.min(hi, v)); }
// Each instrument is written only when what it shows changes: a write is a change to the panel,
// and the fader moving sixty times a second need not be sixty of them.
var shown = {};
function show(name, value, write) { if (shown[name] === value) return; shown[name] = value; write(value); }
function say(row, words) { show('Log' + row, words, function (w) { ce.components.lcd.text('Log', row, w); }); }
function needle(name, value) { show(name, value, function (v) { ce.components.meter.value(name, v); }); }
function own() { return (wind < 0 ? -1 : 1) * Math.round(8 + rain * 40); }
function blow(to, ms) { wind = clamp(to, -100, 100); ce.anim.to('Wind', wind, { duration: ms, curve: 'outCubic' }); }

on('SkyTouch', 'onPointerMove', function (m) {
  var now = ce.time.now();
  if (lastX !== null && now - lastAt < 250) {
    var gust = clamp(((m.x - lastX) / Math.max(16, now - lastAt)) * 55, -100, 100);
    if (Math.abs(gust) > 4) blow(wind + (gust - wind) * 0.4, 260);
  }
  lastX = m.x;
  lastAt = now;
  if (settle) stopTimer(settle);
  settle = after(700, function () { settle = ''; blow(own(), 3200); });
});

function strike(x) {
  strikes += 1;
  var k = (strikes % 3) + 1;
  set('Bolt' + k + '.Transform.x', Math.round(clamp(x, 60, 940) - 70));
  ce.anim.play('Strike' + k);
  var km = 0.4 + Math.random() * 3.6;
  say(2, 'FLASH  ' + km.toFixed(1) + ' KM');
  spoke = ce.time.now();
  after(Math.round(km * 600), function () {
    ce.anim.play('Thunder');
    say(2, 'THUNDER ' + km.toFixed(1) + ' KM');
    spoke = ce.time.now();
  });
}
on('SkyTouch', 'onClick', function (m) { strike(m.x); });

watch('Rain', function (r) {
  rain = r;
  needle('Barometer', Math.round(1032 - r * 58));
});
var pace = -1;
watch('Wind', function (w) {
  needle('Anemometer', Math.round(Math.abs(w) * 1.2));
  // The clouds and the waves run with the wind; a pattern's speed is a write, so only on a change.
  var next = Math.round(Math.abs(w) / 5) * (w < 0 ? -1 : 1);
  if (next === pace) return;
  pace = next;
  var way = w < 0 ? 180 : 0;
  ce.anim.pattern('CloudsFar', { speed: 3 + Math.abs(w) * 0.2, direction: way });
  ce.anim.pattern('CloudsMid', { speed: 5 + Math.abs(w) * 0.4, direction: way });
  ce.anim.pattern('CloudsNear', { speed: 8 + Math.abs(w) * 0.7, direction: way });
  ce.anim.pattern('Crests', { speed: 6 + Math.abs(w) * 0.5, direction: way });
});

function status() {
  var kmh = Math.abs(wind) * 1.2;
  var name = BEAUFORT[0][1];
  for (var i = 0; i < BEAUFORT.length; i += 1) if (kmh >= BEAUFORT[i][0]) name = BEAUFORT[i][1];
  // Sixteen columns: the name in nine (HURRICANE is the longest), the pressure right-aligned in four.
  var hpa = ('    ' + Math.round(1032 - rain * 58)).slice(-4);
  return (name + '         ').slice(0, 9) + hpa + 'HPA';
}
// The second row names the rain, but for four seconds after a flash or its thunder, which it reports.
var spoke = -1e9;
function sky() {
  if (rain < 0.04) return 'CLEAR NIGHT';
  if (rain < 0.25) return 'DRIZZLE';
  if (rain < 0.5) return 'RAIN';
  if (rain < 0.8) return 'HEAVY RAIN';
  return 'DOWNPOUR';
}
// Four times a second: the gauge fills with what falls (and is emptied when full), the screen
// says the weather, and a heavy storm strikes by itself now and then.
function tick() {
  gauge += rain * rain * 0.6;
  if (gauge > 50) gauge = 0;
  needle('Gauge', Math.round(gauge * 2) / 2);
  say(1, status());
  if (ce.time.now() - spoke > 4000) say(2, sky());
  if (rain > 0.7 && Math.random() < (rain - 0.65) * 0.12) strike(80 + Math.random() * 840);
  after(250, tick);
}

// The storm rolls in by itself as the panel opens; from then on the fader is yours.
function roll() {
  if (rolled) return;
  rolled = true;
  ce.anim.to('Rain', 0.6, { duration: 8000, curve: 'inOutSine' });
  blow(34, 6000);
}
defineAction('roll', roll);
say(1, status());
tick();
after(3300, roll);
`;

/** Storm, with this many drops of rain (the measurements make it with 50, 150, 300 and 500). */
export function stormPanel(drops = STORM_DROPS) {
  const f = showpiece('storm', 'Storm', { bg: 'FF03060A', width: SW, height: SH, set: SSET });
  const carried = new Map();
  const next = seeded(1931);

  // --- The sky, back to front ----------------------------------------------------------------------
  gradient(f.label('SkyClear', '', 0, 0, SW, SEA + 2), 180, [[0, '#02040f'], [55, '#0b1736'], [100, '#1e3358']]);
  picture(f.label('Stars', '', 0, 0, SW, 250), starTile(23, 160, 0.35, 1.3, SW, 250), 'cover');
  const moon = picture(f.label('Moon', '', 150, 50, 70, 70), MOON, 'contain');
  glow(moon, 'AADDE8FF', 22);
  gradient(f.label('SkyStorm', '', 0, 0, SW, SEA + 2), 180, [[0, '#07090c'], [60, '#161c24'], [100, '#2a333d']])._children.Transform.opacity = 0;
  const clouds = [['CloudsFar', 0, 170, 'FF3A4656', 41, 520, 170, 14, 40, 80, 0.8], ['CloudsMid', -10, 210, 'FF252F3B', 42, 640, 210, 12, 60, 110, 1], ['CloudsNear', -30, 240, 'FF10151B', 43, 760, 240, 10, 80, 150, 1.1]];
  for (const [name, y, h, tint, seed, tw, th, count, rmin, rmax, scale] of clouds) {
    const layer = f.label(name, '', -200, y, SW + 400, h);
    pattern(layer, { src: CLOUD_TILE(seed, tw, th, count, rmin, rmax), tint, opacity: 100, repeat: 'x', align: 'start', scale, speed: 4, direction: 0 });
    layer._children.Transform.opacity = 0;
  }
  const lit = f.label('CloudsLit', '', -200, -10, SW + 400, 250);
  pattern(lit, { src: CLOUD_TILE(42, 640, 210, 12, 60, 110), tint: 'FFDCE8FF', opacity: 100, repeat: 'x', align: 'start', scale: 1.1, speed: 0 });
  lit._children.Transform.opacity = 0;
  const bolts = [1, 2, 3].map((k) => {
    const b = glow(picture(f.label(`Bolt${k}`, '', 200 + k * 180, 30, 140, 270), bolt(70 + k), 'fill'), 'FF9CC8FF', 16);
    b._children.Transform.opacity = 0;
    return b;
  });

  // --- The sea and the coast -------------------------------------------------------------------------
  gradient(f.label('Sea', '', 0, SEA, SW, DASH_TOP - SEA), 180, [[0, '#0e2236'], [100, '#030a12']]);
  gradient(f.label('SeaStorm', '', 0, SEA, SW, DASH_TOP - SEA), 180, [[0, '#2b3a40'], [100, '#0a1013']])._children.Transform.opacity = 0;
  const crests = f.label('Crests', '', 0, SEA + 4, SW, DASH_TOP - SEA - 4);
  pattern(crests, { src: CREST_TILE, tint: 'FF7FA3C0', opacity: 30, repeat: 'both', scale: 1, speed: 6, direction: 0 });
  pattern(crests, { src: FOAM_TILE, tint: 'FFE8F2FA', opacity: 0, repeat: 'both', scale: 1.3, speed: 0 });
  const horizon = gradient(f.label('HorizonLine', '', 0, SEA - 1, SW, 3), 90, [[0, 'rgba(120,160,200,0)'], [50, 'rgba(160,200,235,0.6)'], [100, 'rgba(120,160,200,0)']]);
  horizon._children.Transform.opacity = 1;
  gradient(f.label('Mist', '', 0, SEA - 70, SW, 140), 180, [[0, 'rgba(120,135,150,0)'], [50, 'rgba(120,135,150,0.55)'], [100, 'rgba(120,135,150,0)']])._children.Transform.opacity = 0;
  picture(f.label('Cliffs', '', 620, SEA - 60, 380, 170), CLIFFS, 'fill');
  const beam = picture(f.label('Beam', '', 840 - 300, SEA - 129, 600, 92), BEAM, 'fill');
  beam._children.Transform.opacity = 0.5;
  picture(f.label('Tower', '', 810, SEA - 126, 60, 100), TOWER, 'contain');
  glow(radial(f.label('Lamp', '', 815, SEA - 140, 50, 40), [[0, 'rgba(255,240,190,0.95)'], [60, 'rgba(255,220,150,0.3)'], [100, 'rgba(0,0,0,0)']]), 'AAFFE9A8', 14);
  picture(f.label('Headland', '', 0, DASH_TOP - 140, 360, 140), HEADLAND, 'fill');
  // Each pine's foot a little into the headland's outline where it stands (HEADLAND's curve at x),
  // and the middle of its box, which it leans about.
  const pines = [[60, 110, 36], [130, 86, 27], [196, 70, 33]].map(([x, h, ground], i) => picture(f.label(`Pine${i + 1}`, '', x - 30, DASH_TOP - 140 + ground + 4 - h, 60, h), PINE(h), 'fill'));

  // --- The rain: drops in sheets, the sheets in turn; splashes on the sea ----------------------------
  const sheets = Array.from({ length: SHEETS }, (_, j) => {
    const sheet = f.add('Container', `Rain${j + 1}`, SHEET.x, SHEET.y, SHEET.w, SHEET.h);
    const bg = sheet._children.Background._children;
    bg.Fill = { ...bg.Fill, colour: '00000000', solidEnabled: false };
    bg.Border = { ...(bg.Border ?? {}), enabled: false };
    sheet._children.Transform.opacity = 0;
    return sheet;
  });
  const dropList = [];
  for (let i = 0; i < drops; i += 1) {
    const depth = next();
    const cycles = depth < 0.35 ? 2 : depth < 0.75 ? 3 : 4;
    const w = r1(1 + depth * 1.6);
    const h = Math.round(12 + depth * 28);
    const x = Math.round(150 + next() * (SHEET.w - 300));
    const alpha = (0.22 + depth * 0.5).toFixed(2);
    const drop = gradient(f.label(`Drop${i + 1}`, '', x, 0, w, h), 180, [[0, 'rgba(190,215,240,0)'], [100, `rgba(214,232,250,${alpha})`]]);
    f.nest(sheets[i % SHEETS], drop);
    dropList.push({ name: `Drop${i + 1}`, cycles, phase: next(), h });
  }
  const splashBox = f.add('Container', 'Splashes', 0, SEA, SW, DASH_TOP - SEA);
  {
    const bg = splashBox._children.Background._children;
    bg.Fill = { ...bg.Fill, colour: '00000000', solidEnabled: false };
    bg.Border = { ...(bg.Border ?? {}), enabled: false };
    splashBox._children.Transform.opacity = 0;
  }
  const splashList = Array.from({ length: SPLASHES }, (_, i) => {
    const y = Math.round(6 + next() * (DASH_TOP - SEA - 20));
    const near = y / (DASH_TOP - SEA);
    const size = 0.6 + near * 1.2;
    const splash = picture(f.label(`Splash${i + 1}`, '', Math.round(next() * (SW - 30)), y, Math.round(24 * size), Math.round(8 * size)), SPLASH, 'fill');
    f.nest(splashBox, splash);
    return { name: `Splash${i + 1}`, cycles: 2 + (i % 3), phase: next() };
  });

  // --- Over the view -----------------------------------------------------------------------------------
  const flash = f.label('Flash', '', 0, 0, SW, DASH_TOP, { fill: 'FFE6EEFF' });
  flash._children.Transform.opacity = 0;
  const title = glow(f.label('Title', 'STORM', 36, 22, 300, 56, { size: 46, colour: 'FFE8F1FA', spacing: 14, align: 'left' }), 'FF5C8BB8', 16);
  const subtitle = f.label('Subtitle', 'A COAST AT NIGHT  ·  PLAY THE WEATHER', 40, 80, 460, 18, { size: 12, colour: 'FF9DB6CC', family: 'JetBrains Mono', weight: 500, spacing: 3, align: 'left' });
  const hint = glow(f.label('SkyHint', 'SWEEP THE SKY FOR WIND  ·  CLICK IT FOR LIGHTNING', 220, 400, 560, 22, { size: 13, colour: 'FFE6F2FF', family: 'JetBrains Mono', weight: 600, spacing: 2 }), 'FF5C8BB8', 10);
  const curtain = f.label('Curtain', '', 0, 0, SW, DASH_TOP, { fill: 'FF000000' });
  curtain._children.Transform.opacity = 0;
  // Where the hand goes: the sky, the pointer's speed across it and a click.
  f.label('SkyTouch', '', 0, 0, SW, SEA + 60);

  // --- The weather station ---------------------------------------------------------------------------
  gradient(f.label('Dash', '', 0, DASH_TOP, SW, SH - DASH_TOP), 180, [[0, '#141a21'], [100, '#06080b']]);
  gradient(f.label('DashLine', '', 0, DASH_TOP - 2, SW, 3), 90, [[0, 'rgba(92,139,184,0.1)'], [50, 'rgba(160,205,240,1)'], [100, 'rgba(92,139,184,0.1)']]);
  const rainFader = f.add('Slider', 'Rain', 44, DASH_TOP + 16, 46, 124, { Behavior: { min: 0, max: 1, step: 0.01, precision: 2, defaultValue: 0, defaultCurrentValue: 0 } });
  rainFader._children.Behavior.orientation = 'vertical';
  wear(rainFader, ['ce:slider:glow'], carried, SSET);
  f.label('RainName', 'RAIN', 27, SH - 24, 80, 16, { size: 11, colour: 'FF9DC3E6', family: 'JetBrains Mono', weight: 600, spacing: 3 });
  const meter = (name, x, w, h, fields, presets) => {
    const m = f.add('Meter', name, x, DASH_TOP + 18, w, h);
    Object.assign(m._children.Meter, { value: fields.valueMin ?? 0, valuePrecision: 0, valueSuffix: '', segments: 24, segmentGap: 2, trackColour: 'FF12181F', showTicks: true, tickCount: 4, showScaleLabels: true, ...fields });
    wear(m, presets, carried, SSET);
    return m;
  };
  meter('Barometer', 120, 170, 124, { orientation: 'arc', valueMin: 960, valueMax: 1040, value: 1032, zones: [{ from: 0, colour: 'FFFF6A55' }, { from: 0.35, colour: 'FFFFC46B' }, { from: 0.65, colour: 'FF7FD1FF' }] }, ['ce:meter:lazy']);
  f.label('BarometerName', 'HPA', 165, SH - 24, 80, 16, { size: 11, colour: 'FF9DC3E6', family: 'JetBrains Mono', weight: 600, spacing: 3 });
  meter('Gauge', 312, 46, 124, { orientation: 'vertical', valueMin: 0, valueMax: 50, segments: 20, zones: [{ from: 0, colour: 'FF4FA3E0' }, { from: 0.7, colour: 'FF8FD3FF' }], showScaleLabels: false }, ['ce:meter:lazy']);
  f.label('GaugeName', 'MM', 295, SH - 24, 80, 16, { size: 11, colour: 'FF9DC3E6', family: 'JetBrains Mono', weight: 600, spacing: 3 });
  meter('Anemometer', 380, 170, 124, { orientation: 'arc', valueMin: 0, valueMax: 120, zones: [{ from: 0, colour: 'FF7FD1FF' }, { from: 0.52, colour: 'FFFFC46B' }, { from: 0.74, colour: 'FFFF6A55' }] }, ['ce:meter:bouncy', 'ce:meter:sticky-peak']);
  f.label('AnemometerName', 'KM/H', 425, SH - 24, 80, 16, { size: 11, colour: 'FF9DC3E6', family: 'JetBrains Mono', weight: 600, spacing: 3 });
  const log = f.add('LcdDisplay', 'Log', 575, DASH_TOP + 26, 300, 84);
  onPalette(log, 'blueWhite');
  Object.assign(log._children.Display, { rows: 2, cols: 16, lines: ['CALM     1032HPA', 'CLEAR NIGHT'], changeEffect: 'roll', splashText: 'STORM|WEATHER STATION' });
  f.label('LogName', 'STATION', 665, SH - 24, 120, 16, { size: 11, colour: 'FF9DC3E6', family: 'JetBrains Mono', weight: 600, spacing: 3 });
  const windKnob = f.add('Knob', 'Wind', 898, DASH_TOP + 26, 76, 76, { Behavior: { min: -100, max: 100, step: 1, precision: 0, defaultValue: 0, defaultCurrentValue: 0 }, Mouse: { dragMode: 'vertical' } });
  wear(windKnob, ['ce:knob:glow'], carried, SSET);
  f.label('WindName', 'WIND', 896, SH - 24, 80, 16, { size: 11, colour: 'FF9DC3E6', family: 'JetBrains Mono', weight: 600, spacing: 3 });

  // --- Scene 1, Boot: as it opens ---------------------------------------------------------------------
  f.clip('Curtain', 'Transform', 0, frames([{ at: 0, opacity: 1 }, { at: 1, opacity: 0 }], { easing: 'inOutQuad' }), 1400);
  f.clip('Title', 'Text', 500, text('fan', 'in', { stagger: 90, duration: 560 }), 1100);
  f.clip('Subtitle', 'Text', 1100, text('typewriter', 'in', { stagger: 22, duration: 110 }), 1100);
  f.clip('SkyHint', 'Text', 2100, text('wipe', 'in', { stagger: 16, duration: 240 }), 900);
  ['Rain', 'Barometer', 'Gauge', 'Anemometer', 'Log', 'Wind'].forEach((name, i) => f.clip(name, 'Transform', 800 + i * 110, frames([{ at: 0, opacity: 0, y: 28 }, { at: 0.7, opacity: 1, y: -3 }, { at: 1, opacity: 1, y: 0 }], { easing: 'outCubic' }), 600));
  f.clip('DashLine', 'Transform', 700, fx('paint:sheen'), 1200);

  // --- Scene 2, Rain: always, a loop --------------------------------------------------------------------
  const fall = 1;
  for (const { name, cycles, phase, h } of dropList) f.clip(name, 'Transform', 0, frames(fallFrames(cycles, phase, -h - 20, SHEET.h + 10)), RAIN_LOOP, fall);
  for (const { name, cycles, phase } of splashList) {
    const list = [];
    for (let k = 0; k < cycles; k += 1) {
      const t = (k + phase) / cycles;
      const start = t - Math.floor(t);
      const end = Math.min(0.99, start + 0.14);
      list.push({ at: r5(start), opacity: 0, scale: 0.3 }, { at: r5(start + 0.005), opacity: 0.9, scale: 0.35 }, { at: r5(end), opacity: 0, scale: 1.5 });
    }
    list.sort((a, b) => a.at - b.at);
    f.clip(name, 'Transform', 0, frames([{ at: 0, opacity: 0, scale: 0.3 }, ...list.filter((fr) => fr.at > 0 && fr.at < 1), { at: 1, opacity: 0, scale: 0.3 }]), RAIN_LOOP, fall);
  }

  // --- Scene 3, Beacon: the lighthouse sweeps, always ---------------------------------------------------
  const beacon = 2;
  f.clip('Beam', 'Transform', 0, frames([{ at: 0, rotate: -26 }, { at: 0.5, rotate: 24 }, { at: 1, rotate: -26 }], { easing: 'inOutSine' }), 7000, beacon);
  f.clip('Lamp', 'Transform', 0, frames([{ at: 0, scale: 1 }, { at: 0.25, scale: 1.25 }, { at: 0.5, scale: 1 }, { at: 0.75, scale: 1.25 }, { at: 1, scale: 1 }], { easing: 'inOutSine' }), 7000, beacon);

  // --- Scene 4, Weather: the RAIN fader's value is its playhead ------------------------------------------
  const weather = 3;
  const by = (name, list) => f.clip(name, 'Transform', 0, frames(list), 1000, weather);
  by('SkyStorm', [{ at: 0, opacity: 0 }, { at: 0.45, opacity: 1 }, { at: 1, opacity: 1 }]);
  by('Stars', [{ at: 0, opacity: 1 }, { at: 0.2, opacity: 0 }, { at: 1, opacity: 0 }]);
  by('Moon', [{ at: 0, opacity: 1 }, { at: 0.28, opacity: 0 }, { at: 1, opacity: 0 }]);
  by('CloudsFar', [{ at: 0, opacity: 0.12 }, { at: 0.3, opacity: 0.9 }, { at: 1, opacity: 1 }]);
  by('CloudsMid', [{ at: 0, opacity: 0 }, { at: 0.15, opacity: 0 }, { at: 0.5, opacity: 0.95 }, { at: 1, opacity: 1 }]);
  by('CloudsNear', [{ at: 0, opacity: 0 }, { at: 0.35, opacity: 0 }, { at: 0.75, opacity: 1 }, { at: 1, opacity: 1 }]);
  by('SeaStorm', [{ at: 0, opacity: 0 }, { at: 0.6, opacity: 1 }, { at: 1, opacity: 1 }]);
  by('Mist', [{ at: 0, opacity: 0 }, { at: 0.5, opacity: 0.35 }, { at: 1, opacity: 0.75 }]);
  by('HorizonLine', [{ at: 0, opacity: 1 }, { at: 0.5, opacity: 0.2 }, { at: 1, opacity: 0.1 }]);
  by('Beam', [{ at: 0, opacity: 0.45 }, { at: 1, opacity: 0.9 }]);
  by('Splashes', [{ at: 0, opacity: 0 }, { at: 0.08, opacity: 0 }, { at: 0.45, opacity: 1 }, { at: 1, opacity: 1 }]);
  // Still there once the storm has rolled in (to 0.6), and gone only in a downpour.
  by('SkyHint', [{ at: 0, opacity: 1 }, { at: 0.7, opacity: 1 }, { at: 0.85, opacity: 0 }, { at: 1, opacity: 0 }]);
  sheets.forEach((sheet, j) => {
    const from = 0.03 + j * 0.115;
    by(sheet._children.Core.name, [{ at: 0, opacity: 0 }, { at: r3(from), opacity: 0 }, { at: r3(from + 0.09), opacity: 1 }, { at: 1, opacity: 1 }]);
  });
  // The foam comes up on the waves: a pattern of their own, faded apart from the waves themselves.
  f.clip('Crests', `Patterns.${patternNames(crests)[1]}`, 0, frames([{ at: 0, opacity: 0 }, { at: 0.4, opacity: 0 }, { at: 1, opacity: 1 }]), 1000, weather);

  // --- Scene 5, Gust: the WIND knob's value is its playhead (the middle is still air) --------------------
  const gust = 4;
  const lean = (name, list) => f.clip(name, 'Transform', 0, frames(list, { easing: 'linear' }), 1000, gust);
  for (const sheet of sheets) lean(sheet._children.Core.name, [{ at: 0, rotate: SHEET.lean }, { at: 0.5, rotate: 0 }, { at: 1, rotate: -SHEET.lean }]);
  // A pine bends about its foot (the clip's origin).
  pines.forEach((pine, i) => f.clip(pine._children.Core.name, 'Transform', 0,
    { ...frames([{ at: 0, rotate: -(14 - i * 3) }, { at: 0.5, rotate: 0 }, { at: 1, rotate: 14 - i * 3 }], { easing: 'linear' }), origin: { x: 0.5, y: 1 } }, 1000, gust));
  [['CloudsFar', 24], ['CloudsMid', 50], ['CloudsNear', 90], ['CloudsLit', 50]].forEach(([name, push]) => lean(name, [{ at: 0, x: -push }, { at: 1, x: push }]));

  // --- Scenes 6 to 8, Strike: a bolt each, the sky lit, the clouds lit from inside ------------------------
  for (const k of [1, 2, 3]) {
    const at = 4 + k;
    f.clip(`Bolt${k}`, 'Transform', 0, frames([{ at: 0, opacity: 0 }, { at: 0.03, opacity: 1 }, { at: 0.16, opacity: 0.15 }, { at: 0.24, opacity: 1 }, { at: 0.5, opacity: 0.5 }, { at: 1, opacity: 0 }]), 700, at);
    f.clip('Flash', 'Transform', 0, frames([{ at: 0, opacity: 0 }, { at: 0.03, opacity: 0.55 }, { at: 0.12, opacity: 0.04 }, { at: 0.22, opacity: 0.35 }, { at: 0.45, opacity: 0 }, { at: 1, opacity: 0 }]), 700, at);
    f.clip('CloudsLit', 'Transform', 0, frames([{ at: 0, opacity: 0 }, { at: 0.03, opacity: 0.85 }, { at: 0.16, opacity: 0.2 }, { at: 0.26, opacity: 0.75 }, { at: 1, opacity: 0 }]), 700, at);
  }

  // --- Scene 9, Thunder: the coast shakes ----------------------------------------------------------------
  const thunder = 8;
  ['Cliffs', 'Tower', 'Lamp', 'Headland', ...pines.map((p) => p._children.Core.name)].forEach((name, i) => f.clip(name, 'Transform', i * 15, jitter(4 - (i % 2)), 900, thunder));
  f.clip('Flash', 'Transform', 0, frames([{ at: 0, opacity: 0 }, { at: 0.1, opacity: 0.06 }, { at: 1, opacity: 0 }]), 900, thunder);

  f.script('Storm', STORM_SCRIPT);
  const panel = f.scenes([
    { name: 'Boot', length: 3200, loop: false, markers: [{ at: 3200, action: 'roll' }] },
    { name: 'Rain', length: RAIN_LOOP, loop: true },
    { name: 'Beacon', length: 7000, loop: true },
    { name: 'Weather', length: 1000, trigger: { type: 'script' }, loop: false, clock: { source: 'value', control: 'Rain', follow: 'smooth' } },
    { name: 'Gust', length: 1000, trigger: { type: 'script' }, loop: false, clock: { source: 'value', control: 'Wind', follow: 'smooth' } },
    { name: 'Strike1', length: 700, trigger: { type: 'script' }, loop: false },
    { name: 'Strike2', length: 700, trigger: { type: 'script' }, loop: false },
    { name: 'Strike3', length: 700, trigger: { type: 'script' }, loop: false },
    { name: 'Thunder', length: 900, trigger: { type: 'script' }, loop: false },
  ]);
  panel.animationPresets = [...carried.values()];
  return panel;
}
const storm = () => stormPanel();

export const SHOWPIECES = [
  ['reactor', reactor],
  ['night-drive', nightDrive],
  ['deep-zoom', deepZoom],
  ['storm', storm],
];
