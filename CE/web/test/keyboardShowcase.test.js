// keyboardShowcase.test.js — the Keyboard showcase's engine (docs/design/component-presets.md, The
// Keyboard): how a key goes down and lights (utils/keyboardLayout.js keyboardLook, keyLightCss), the
// Demo that plays on its own keys in Preview (utils/keyboardDemo.js), and a fix found on the way: a
// click on the keyboard's edge played note 0.

import test from 'node:test';
import assert from 'node:assert/strict';

import { createControl } from '../src/CE_Application/models/componentTypes.js';
import { keyboardKeys, keyboardLook, keyboardNoteAt, keyLightCss, pitchHue } from '../src/CE_Application/utils/keyboardLayout.js';
import { DEMO_KINDS, demoHeld, demoLength } from '../src/CE_Application/utils/keyboardDemo.js';

const keyboard = (settings = {}) => {
  const control = createControl('Keyboard');
  Object.assign(control._children.Keyboard, settings);
  return control;
};

test('a click off the keys is no note: the edge and a light guide\'s strip play nothing', () => {
  const kb = keyboard();
  assert.equal(keyboardNoteAt(kb, 320, 90, 160, 2), null, 'the top edge');
  assert.equal(keyboardNoteAt(kb, 320, 90, 160, 89), null, 'the bottom edge');
  const guided = keyboard({ lightGuide: true });
  const [first] = keyboardKeys(guided, 320, 90);
  assert.ok(first.rect.y >= 6 + 9, 'the keys start below the strip of lamps');
  assert.equal(keyboardNoteAt(guided, 320, 90, first.rect.x + 4, 9), null, 'the lamps are not keys');
  assert.equal(keyboardNoteAt(guided, 320, 90, first.rect.x + 4, first.rect.y + first.rect.h * 0.9), first.note);
});

test('the defaults draw a key as it always was: flat, the held colour, no afterglow, no glow', () => {
  assert.deepEqual(keyboardLook(keyboard()), {
    travel: 'flat', pressMs: 40, releaseMs: 90, spring: 0, glow: 0, colourBy: 'held', afterglowMs: 0, lightGuide: false, guideH: 0,
  });
  const odd = keyboardLook(keyboard({ keyTravel: 'bounce', pressMs: 9000, spring: 4, colourBy: 'mood', afterglowMs: -5 }));
  assert.deepEqual([odd.travel, odd.pressMs, odd.spring, odd.colourBy, odd.afterglowMs], ['flat', 400, 1, 'held', 0], 'held to its words and ranges');
});

test('a lit key takes the held colour, paler the softer it was played, or a colour of its own note', () => {
  const look = (colourBy) => ({ ...keyboardLook(keyboard()), colourBy });
  const args = { note: 60, held: 'FF5B9BD5', key: 'FFE8E8E8' };
  assert.equal(keyLightCss(look('held'), { ...args, velocity: 20 }), 'rgb(91,155,213)');
  assert.equal(keyLightCss(look('velocity'), { ...args, velocity: 127 }), 'rgb(91,155,213)', 'hardest is the held colour itself');
  const soft = keyLightCss(look('velocity'), { ...args, velocity: 1 }).match(/\d+/g).map(Number);
  assert.ok(soft[0] > 91 && soft[0] < 232, `softest is between the key and the held colour: ${soft}`);
  assert.equal(keyLightCss(look('pitch'), { ...args, note: 60 }), 'hsl(0, 78%, 56%)');
  assert.equal(pitchHue(67), 210, 'G a hue of its own');
  assert.equal(pitchHue(72), pitchHue(60), 'every C alike');
});

test('the demo plays in the keyboard\'s own key, inside its range, a phrase or chords, and loops', () => {
  assert.deepEqual(DEMO_KINDS, ['off', 'phrase', 'chords']);
  assert.equal(demoLength('off'), 0);
  assert.deepEqual(demoHeld('off', 100), []);
  const range = { lowNote: 48, highNote: 72, context: { root: 0, scale: 'major' } };
  const notes = new Set();
  for (let t = 0; t < demoLength('phrase'); t += 20) for (const { note } of demoHeld('phrase', t, range)) notes.add(note);
  for (const note of notes) {
    assert.ok(note >= 48 && note <= 72, `${note} on the keys`);
    assert.ok([0, 2, 4, 5, 7, 9, 11].includes(note % 12), `${note} in C major`);
  }
  assert.ok(notes.size >= 5, 'a phrase, not a note');
  assert.deepEqual(demoHeld('phrase', 10, range), demoHeld('phrase', 10 + demoLength('phrase'), range), 'it loops');
  const chord = demoHeld('chords', 100, range).map((e) => e.note);
  assert.deepEqual(chord, [48, 52, 55], 'C major first');
  const minor = demoHeld('chords', 100, { lowNote: 36, highNote: 84, context: { root: 9, scale: 'minor' } }).map((e) => e.note % 12);
  assert.deepEqual(minor, [9, 0, 4], 'A minor in A minor');
  const velocities = new Set();
  for (let t = 0; t < demoLength('phrase'); t += 20) for (const { velocity } of demoHeld('phrase', t, range)) velocities.add(velocity);
  assert.ok(velocities.size > 4, 'played harder and softer, for a light that follows velocity');
  assert.deepEqual(demoHeld('phrase', 10, { lowNote: 100, highNote: 102 }), [], 'off the keys it rests, rather than play wrong notes');
});

// --- The keys as parts, the note triggers and the names thrown ---------------------------------------

import { createKeyframePlayer, NOTE_TRIGGER_TYPES, KEYFRAME_TRIGGER_TYPES, EMIT_SHOWS } from '../src/CE_Application/utils/keyframeAnimation.js';
import { resolveInteractiveControl } from '../src/CE_Application/utils/interactionRuntime.js';
import { applyPresetPatch } from '../src/CE_Application/utils/animationPresetModel.js';
import { setNestedValue } from '../src/CE_Application/stores/controlTreeUtils.js';
import { keyboardPartNames, KEYBOARD_PARTS } from '../src/CE_Application/utils/keyboardLayout.js';
import { KEYBOARD_PRESETS } from '../src/CE_Application/utils/keyboardPresets.js';
import { chordName, noteLabel } from '../src/CE_Application/utils/chordNames.js';
import { chordName as builderChordName } from '../src/CE_Application/utils/chordBuilder.js';

const wearing = (...slugs) => {
  const kb = keyboard();
  for (const slug of slugs) {
    const { patch, reason } = applyPresetPatch(kb, KEYBOARD_PRESETS.find((e) => e.slug === slug).preset);
    assert.ok(patch, `${slug}: ${reason}`);
    for (const [path, value] of Object.entries(patch)) setNestedValue(kb, path, value);
  }
  return kb;
};
/** A frame of the player as CanvasControl gives it: the keys the keyboard shows down. */
const frame = (player, kb, keysHeld) => {
  const runtime = resolveInteractiveControl(kb, { previewSessionOverride: true }).runtime;
  return player.next({ ...runtime, signals: { ...(runtime.signals ?? {}), keysHeld } });
};

test('a keyboard\'s keys are parts of their own: every key, the keys held, the keys in the key; never a button\'s `key`', () => {
  assert.deepEqual(KEYBOARD_PARTS, ['pianoKey', 'heldKey', 'scaleKey']);
  assert.deepEqual(keyboardPartNames(keyboard()), KEYBOARD_PARTS);
  assert.deepEqual(keyboardPartNames(createControl('Knob')), []);
  assert.ok(!KEYBOARD_PARTS.includes('key'));
  for (const type of ['noteOn', 'noteOff', 'chord']) assert.ok(KEYFRAME_TRIGGER_TYPES.includes(type) && NOTE_TRIGGER_TYPES.includes(type));
  assert.ok(EMIT_SHOWS.includes('note') && EMIT_SHOWS.includes('chord'));
});

test('a key going down fires noteOn once, a key let go noteOff, and the first frame only learns what is down', () => {
  const kb = wearing('ripple');
  const player = createKeyframePlayer({ now: () => 0 });
  assert.deepEqual(frame(player, kb, [60]).fired, [], 'a key already down as it opens has not been played');
  assert.deepEqual(frame(player, kb, [60]).fired, []);
  const played = frame(player, kb, [60, 64]);
  assert.deepEqual(played.fired, ['ripple']);
  assert.equal(played.parts.get('pianoKey').length, 1, 'it plays on every key');
  assert.match(played.parts.get('pianoKey')[0], /var\(--ce-rank-chosen/, 'out from the key played');
  assert.deepEqual(frame(player, kb, [60]).fired, [], 'a key let go is not a key played');
});

test('a note\'s name is thrown for the key that went down, a chord\'s once three keys are down and as it changes', () => {
  const kb = wearing('note-names', 'chord-names');
  const player = createKeyframePlayer({ now: () => 0 });
  frame(player, kb, []);
  const one = frame(player, kb, [60]);
  assert.deepEqual(one.emits.map((w) => [w.name, w.emit.shows, w.value]), [['noteNames', 'note', 60]]);
  frame(player, kb, [60, 64]);
  const chord = frame(player, kb, [60, 64, 67]);
  const said = chord.emits.filter((w) => w.emit.shows === 'chord').map((w) => chordName(w.value));
  assert.deepEqual(said, ['C'], 'C major, once, as the third key goes down');
  const minor = frame(player, kb, [57, 60, 64]);
  assert.deepEqual(minor.emits.filter((w) => w.emit.shows === 'chord').map((w) => chordName(w.value)).at(-1), 'Am', 'and again as it changes');
  assert.equal(noteLabel(60), 'C4');
  assert.equal(builderChordName([57, 60, 64, 67]), chordName([57, 60, 64, 67]), 'the builder names chords as it did');
});

test('the key presets are refused on anything but a keyboard, with the reason', () => {
  const knob = createControl('Knob');
  const reason = (slug) => applyPresetPatch(knob, KEYBOARD_PRESETS.find((e) => e.slug === slug).preset).reason;
  assert.match(reason('note-names'), /keyboard's keys go down, and this control is no keyboard/);
  assert.match(reason('ripple'), /part this control does not have: pianoKey/);
  assert.match(reason('power-on-sweep'), /pianoKey/);
  const button = createControl('Button');
  assert.match(applyPresetPatch(button, KEYBOARD_PRESETS.find((e) => e.slug === 'chord-names').preset).reason, /no keyboard/);
});

// --- The library and the panels ----------------------------------------------------------------------

import { COMPONENT_PRESETS } from '../src/CE_Application/stores/animationPresetLibrary.js';
import { KEYBOARD_PRESET_GROUPS } from '../src/CE_Application/utils/keyboardPresets.js';
import { BUTTON_PANELS, CHOICE_PANELS, KEYBOARD_PANELS, KNOB_PANELS, LCD_PANELS, METER_PANELS, SLIDER_PANELS } from '../scripts/componentPanels.js';
import { getControlSet, resolveColourLiteral } from '../src/CE_Application/models/controlSets.js';
import { finishedColour } from '../src/CE_Application/utils/materialFilter.js';
import { presetFileText, readPresetFile, presetLink } from '../src/CE_Application/utils/animationPresetModel.js';

const pascal = (slug) => slug.replace(/(^|-)([a-z])/g, (_, __, c) => c.toUpperCase());

test('the catalogue: seven groups in order, 27 presets under Keyboard, each surviving its own file, after the LCD in the library', () => {
  assert.deepEqual(KEYBOARD_PRESET_GROUPS.map((g) => g.id), ['attention', 'playing', 'travel', 'light', 'notes-in', 'words', 'together']);
  assert.equal(KEYBOARD_PRESETS.length, 27);
  for (const entry of KEYBOARD_PRESETS) {
    assert.equal(entry.id, `ce:keyboard:${entry.slug}`);
    assert.equal(entry.preset.category, 'Keyboard');
    assert.deepEqual(readPresetFile(presetFileText(entry.preset)).preset, entry.preset, `${entry.slug} survives its own file`);
  }
  assert.deepEqual(COMPONENT_PRESETS.map((e) => e.component).slice(-42), ['LCD', 'Keyboard', 'Pixel Display', 'Envelope', 'XY pad', 'Step Sequencer', 'Pitch and mod wheels', 'Drum Pads', 'Crossfader', 'Chord Pad and Arp', 'Note Ribbon', 'Transport', 'Matrix', 'Looper', 'Macro', 'Turing machine', 'Recorder', 'Orbit', 'Kinetic', 'Constellation', 'Timbre', 'Router', 'Phrase', 'Setlist', 'Harmoniser', 'SplitZone', 'Constraint', 'Numpad', 'Panic', 'Touch strip', 'Label', 'Combobox', 'Listbox', 'Text input', 'Number', 'Range', 'Progress bar', 'Shape', 'Tab container', 'Scroll area', 'Image', 'Group and Container']);
  const listed = COMPONENT_PRESETS.find((e) => e.component === 'Keyboard');
  assert.equal(listed.groups.reduce((n, g) => n + g.entries.length, 0), KEYBOARD_PRESETS.length);
});

test('the settings presets set only what they say, and a demo and an echo never come on unasked', () => {
  const settingsOnly = KEYBOARD_PRESETS.filter((e) => ['playing', 'travel', 'light', 'notes-in'].includes(e.group));
  for (const entry of settingsOnly) {
    assert.deepEqual(entry.preset.animations, {}, entry.slug);
    for (const path of Object.keys(entry.preset.fields)) assert.match(path, /^Keyboard\./, entry.slug);
  }
  const kb = keyboard();
  assert.equal(kb._children.Keyboard.echo, false, 'echo is off unless asked for (the owner, 2026-11-28)');
  assert.equal(kb._children.Keyboard.demo, 'off');
  assert.deepEqual(KEYBOARD_PRESETS.filter((e) => e.preset.fields?.['Keyboard.echo'] === true).map((e) => e.slug), ['echo-midi-in']);
});

test('the showcase: seven panels, one a group, each in a set no other component uses, every keyboard wearing its preset', () => {
  assert.deepEqual(KEYBOARD_PANELS.map(([id]) => id), ['keyboard-attention', 'keyboard-playing', 'keyboard-travel', 'keyboard-light', 'keyboard-notes-in', 'keyboard-words', 'keyboard-together']);
  const taken = new Set([...KNOB_PANELS, ...SLIDER_PANELS, ...BUTTON_PANELS, ...CHOICE_PANELS, ...METER_PANELS, ...LCD_PANELS].map(([, make]) => make().controlSet.id));
  const seen = new Set();
  for (const [id, make] of KEYBOARD_PANELS) {
    const panel = make();
    const set = panel.controlSet.id;
    assert.ok(!taken.has(set) && !seen.has(set), `${id}: ${set} is its own`);
    seen.add(set);
    const group = id.slice('keyboard-'.length);
    const entries = KEYBOARD_PRESETS.filter((e) => e.group === group);
    const keyboards = panel.controls.filter((c) => c._children.Core.controlType === 'Keyboard');
    assert.deepEqual(keyboards.map((c) => c._children.Core.name), entries.map((e) => pascal(e.slug)), id);
    for (const entry of entries) {
      const kb = keyboards.find((c) => c._children.Core.name === pascal(entry.slug));
      for (const [path, value] of Object.entries(entry.preset.fields ?? {})) assert.deepEqual(kb._children.Keyboard[path.slice('Keyboard.'.length)], value, `${entry.slug}: ${path}`);
      for (const name of Object.keys(entry.preset.animations)) {
        assert.ok(Object.values(kb._children.Animations?._children ?? {}).some((node) => presetLink(node)?.id === entry.id), `${entry.slug}: ${name} linked`);
      }
    }
    // It carries what its controls follow: a preset's animations, or the settings it set (utils/presetSettings.js).
    const animated = entries.filter((e) => Object.keys(e.preset.animations).length || Object.keys(e.preset.fields ?? {}).length).map((e) => e.id).sort();
    assert.deepEqual((panel.animationPresets ?? []).map((p) => p.id).sort(), animated, `${id} carries what it wears`);
  }
});

test('what each panel gives its keyboards to do: a demo to play, the panel\'s key, a script', () => {
  const panel = (id) => KEYBOARD_PANELS.find(([panelId]) => panelId === id)[1]();
  const kb = (p, name) => p.controls.find((c) => c._children.Core.name === name)._children.Keyboard;
  const playing = panel('keyboard-playing');
  assert.deepEqual(playing.musicalContext, { root: 2, scale: 'minor', enabled: true }, 'D minor');
  for (const name of ['LatchChords', 'ScaleGuide', 'SnapToKey', 'OnlyInKey']) assert.deepEqual([kb(playing, name).key, kb(playing, name).scale], [2, 'minor'], name);
  for (const id of ['keyboard-travel', 'keyboard-light', 'keyboard-words']) {
    for (const c of panel(id).controls.filter((x) => x._children.Core.controlType === 'Keyboard')) assert.notEqual(c._children.Keyboard.demo, 'off', `${id} ${c._children.Core.name} plays in Preview`);
  }
  assert.equal(kb(panel('keyboard-light'), 'Rainbow').demo, 'chords', 'a rainbow is a chord');
  assert.equal(kb(panel('keyboard-words'), 'ChordNames').demo, 'chords');
  assert.match(panel('keyboard-attention').scripts[0].source, /ce\.anim\.play\('LookHere', 'lookHere'\)/);
  assert.equal(kb(panel('keyboard-notes-in'), 'EchoMidiIn').echo, true);
});

const luminance = (argb) => [2, 4, 6].map((at) => parseInt(argb.slice(at, at + 2), 16) / 255)
  .map((c) => (c <= 0.03928 ? c / 12.92 : ((c + 0.055) / 1.055) ** 2.4))
  .reduce((sum, c, i) => sum + c * [0.2126, 0.7152, 0.0722][i], 0);
const contrast = (a, b) => { const [hi, lo] = [luminance(a), luminance(b)].sort((x, y) => y - x); return (hi + 0.05) / (lo + 0.05); };

test('every caption on a Keyboard panel reads at 4.5:1 on the panel as its set finishes it', () => {
  let captions = 0;
  for (const [id, make] of KEYBOARD_PANELS) {
    const panel = make();
    const set = getControlSet(panel.controlSet.id);
    const ground = finishedColour(panel.bgColour, set.panel?.material, set.lamp);
    for (const label of panel.controls.filter((c) => c._children.Core.controlType === 'Label')) {
      const ink = resolveColourLiteral(label._children.Text._children.Fill.colour, set);
      assert.ok(contrast(ink, ground) >= 4.5, `${id} ${label._children.Core.name}: ${ink} on ${ground} is ${contrast(ink, ground).toFixed(2)}`);
      captions += 1;
    }
  }
  assert.ok(captions >= 27 * 3, `${captions} captions`);
});

test('the demo plays in Preview only: an exported plug-in says testSignals={false}, and it lights keys without sending', async () => {
  const { readFileSync } = await import('node:fs');
  const surface = readFileSync(new URL('../src/CE_Application/editor/PanelPreviewSurface.svelte', import.meta.url), 'utf8');
  assert.match(surface, /const keyboardDemoKind = \(control\) => \(testSignals && isKeyboardControl\(control\)/, 'gated as a meter\'s test signal is');
  const demoBlock = surface.slice(surface.indexOf('function ensureKeyboardDemo'), surface.indexOf('// --- Drum Pads'));
  assert.match(demoBlock, /updatePanelPreviewSession\(id, \{ keyboardDemo: notes \}\)/, 'through the session store alone');
  assert.doesNotMatch(demoBlock, /playKeyboardKey|patchControlSession|sendNoteBytes/, 'never the path that sends a note or a binding');
  const player = readFileSync(new URL('../src/Player.svelte', import.meta.url), 'utf8');
  assert.match(player, /<PanelPreviewSurface[^>]*testSignals=\{false\}/);
});
