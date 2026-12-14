/**
 * animationPresetModel.js — an animation preset a person saves, applies linked, and shares as a file:
 * the Animation Designer's step 4 (docs/design/animation-designer.md, Presets).
 *
 * The built-in presets (animationPresets.js) are code: each knows the state change it animates and
 * writes it. A person's preset is data, made from animations they built, so it has to carry what
 * those animations depend on to work anywhere else:
 *
 *   { format: 'ceditor-animation-preset', version: 1,
 *     id,                        // stable across machines: what a linked animation follows
 *     name, category, tags,
 *     size,                      // 'effect' (one animation) or 'recipe' (several, on one control)
 *     colours,                   // 'keep' its colours, or leave colour to the 'control' it goes on
 *     revision,                  // goes up each time the preset is changed
 *     animations: { name: node },// as the control stores them, minus the link
 *     states: { Key: { when, rule?, patches: { component, parts } } },  // the changes they ease;
 *                                // `rule` a condition over the value (Overload: valueNormalized > 0.9)
 *     fields: { path: value } }  // settings a recipe needs: the name/value swap's Text.shows, a
 *                                // knob's readout shown (Behavior.showHandleLabels) and hidden at
 *                                // rest (Parts.labelCurrent.opacity)
 *
 * TARGETS ARE ALREADY RELATIVE. A stored target is a path from the control down — `Parts.bodyCap…`,
 * `Background.Fill.colour`, `Transform` — never the control's name, so "Cutoff › Labels › Title" is
 * already "the control's title label". A preset goes on any control that has what its paths and
 * triggers name, and `presetNeeds` says what that is.
 *
 * LINKED, AS A CONTROL SET IS. Applied linked, each animation is written whole — the player and an
 * export need nothing they did not need before — with `preset: { id, revision, from }` naming what it
 * follows (`from` is its name in the preset). A field that differs from the version it follows is an
 * override. When the preset changes, a linked animation takes every field it has not overridden;
 * Revert, Clear overrides and Detach work as they do for a control set; Apply to preset writes a
 * control's overrides into the preset and every animation that follows it.
 */
import { wheelRest } from './wheelMotion.js';
import { crossfaderRest } from './crossfaderMotion.js';
import { curveMode } from './curveLayout.js';
import { CURVE_DEMO_MODE, CURVE_EQ_SWITCHES, CURVE_FILTER_SWITCHES, CURVE_HAND_SWITCHES, CURVE_WAVE_SWITCHES } from './curveMotion.js';
import { resolveDrumPads, chokedBy, PAD_CORNERS, cornerAction, ROLL_MODES } from './drumPadLayout.js';
import { uniqueAnimationName, animationsPatch, triggersTie } from './animationModel.js';
import { settingsFollowerCounts, withSettingsLink } from './presetSettings.js';
import { controlDrawsValue } from './valueDrawn.js';
import {
  LINK_KEY, PRESET_FORMAT, PRESET_FORMAT_VERSION, cleanPreset,
} from './animationPresetFormat.js';

// The format — reading, checking and writing a preset — lives in animationPresetFormat.js, which
// imports nothing, so the saved document (stores/panelModel.js) and the export tools that run under
// plain Node can read it without the whole animation model.
export {
  PRESET_FORMAT, PRESET_FORMAT_VERSION, PRESET_FILE_EXTENSION, PRESET_SIZES, PRESET_COLOURS, LINK_KEY,
  cleanPreset, readPresetFile, presetFileText, presetFileName,
} from './animationPresetFormat.js';
import { readTrigger } from './interactionRuntime.js';
import { labelShows } from './labelShows.js';
import { sliderWordsRefusal, isSliderFamily } from './anatomyWords.js';
import { setByAuthor } from './authorsStateValue.js';
import { BUTTON_DEVICE_PARTS, BUTTON_DEVICE_TYPES, buttonDeviceDrawn } from '../models/buttonDeviceParts.js';
import { METER_CELL_PART, METER_DEVICE_PARTS, METER_DEVICE_TYPES, meterDeviceDrawn, meterDrawsCells, meterPartNames, meterPlainLamps } from '../models/meterDeviceParts.js';
import { anatomyForm } from '../models/controlAnatomy.js';
import { LEVEL_TRIGGER_TYPES, NOTE_TRIGGER_TYPES } from './keyframeAnimation.js';
import { keyboardPartNames } from './keyboardLayout.js';
import { scrollGeometry } from './scrollAreaLayout.js';
import { barTitles, readMenuBar } from './menuBarModel.js';
import { imageHasPicture } from './imageMotion.js';
import { choicePartNames } from './choiceGroupLayout.js';

/** The fields of an animation that are its identity in a control, not a setting. */
const IDENTITY = new Set(['_type', 'name', LINK_KEY]);

const deepCopy = (value) => (value === undefined ? undefined : JSON.parse(JSON.stringify(value)));

/** Equal as data: object keys in any order, arrays in theirs. */
export function sameValue(a, b) {
  return stableText(a) === stableText(b);
}

function stableText(value) {
  if (Array.isArray(value)) return `[${value.map(stableText).join(',')}]`;
  if (value && typeof value === 'object') {
    return `{${Object.keys(value).sort().filter((key) => value[key] !== undefined).map((key) => `${JSON.stringify(key)}:${stableText(value[key])}`).join(',')}}`;
  }
  return JSON.stringify(value ?? null);
}

/** A new preset id: random, so two people's presets never share one. */
export function newPresetId(random = Math.random) {
  let text = '';
  for (let i = 0; i < 12; i += 1) text += Math.floor(random() * 36).toString(36);
  return `ap_${text}`;
}

const COLOUR_PATH = /(^|\.)(colour|color|tint|gradient)$/i;

/** A copy of an animation node with its colours taken out (frames, a text effect's colour). */
function withoutColours(node) {
  const copy = deepCopy(node);
  if (Array.isArray(copy.frames)) {
    copy.frames = copy.frames.map((frame) => {
      const { fill, text, ...rest } = frame ?? {};
      return rest;
    });
  }
  if (copy.kind === 'text') copy.colour = null;
  return copy;
}

/** A state's key in a control, matched as triggers match it: ignoring case. */
function stateKey(states, name) {
  const wanted = String(name ?? '').toLowerCase();
  return Object.keys(states ?? {}).find((key) => key.toLowerCase() === wanted) ?? null;
}

/** The state names an animation's trigger depends on (not '*' or 'default'). */
function triggerStates(node) {
  const trigger = readTrigger(node);
  if (trigger.type !== 'stateChange') return [];
  return [...new Set([...trigger.to, ...(trigger.leaving ? trigger.from : [])])]
    .filter((name) => name && name !== '*' && name !== 'default');
}

/** Whether a state patch path is one of the paths an animation's targets move. */
function patchMoved(path, targets, part = '') {
  return targets.some((target) => {
    const targetPath = String(target?.path ?? '');
    const full = part ? `Parts.${part}.${path}` : path;
    return targetPath === full || targetPath.startsWith(`${full}.`) || full.startsWith(`${targetPath}.`);
  });
}

/**
 * A preset made from some of a control's animations. Only the state changes those animations ease
 * go with them — a Hover state's scale for a hover lift, not everything Hover also does — and,
 * with `colours: 'control'`, no colour at all.
 */
export function buildPreset(control, names, { id = newPresetId(), name = '', category = '', tags = [], colours = 'keep', revision = 1 } = {}) {
  const all = control?._children?.Animations?._children ?? {};
  const chosen = (Array.isArray(names) ? names : [names]).filter((key) => all[key]);
  if (!chosen.length) return { preset: null, reason: 'Choose an animation to save.' };
  const keepColours = colours !== 'control';
  const animations = {};
  for (const key of chosen) {
    const { [LINK_KEY]: _link, ...node } = deepCopy(all[key]);
    animations[key] = keepColours ? node : withoutColours(node);
  }

  const controlStates = control?._children?.States?._children ?? {};
  const states = {};
  for (const node of Object.values(animations)) {
    const targets = Array.isArray(node.targets) ? node.targets : [];
    for (const wanted of triggerStates(node)) {
      const key = stateKey(controlStates, wanted);
      if (!key) continue;
      const source = controlStates[key];
      const entry = states[key] ?? {
        when: deepCopy(source?.when ?? {}),
        ...(String(source?.rule ?? '').trim() ? { rule: String(source.rule).trim() } : {}),
        patches: { component: {}, parts: {} },
      };
      if (String(node.kind ?? 'transition') === 'transition') {
        for (const [path, value] of Object.entries(source?.patches?.component ?? {})) {
          if (!patchMoved(path, targets)) continue;
          if (!keepColours && COLOUR_PATH.test(path)) continue;
          entry.patches.component[path] = deepCopy(value);
        }
        for (const [part, patch] of Object.entries(source?.patches?.parts ?? {})) {
          for (const [path, value] of Object.entries(patch ?? {})) {
            if (!patchMoved(path, targets, part)) continue;
            if (!keepColours && COLOUR_PATH.test(path)) continue;
            entry.patches.parts[part] = { ...(entry.patches.parts[part] ?? {}), [path]: deepCopy(value) };
          }
        }
      }
      states[key] = entry;
    }
  }

  // The name/value swap waits for its words to become the value or the name, which only a Label
  // showing "name, value while touched" ever does.
  const fields = {};
  const waitsForWords = Object.values(animations).some((node) => node.kind === 'text'
    && readTrigger(node).type === 'textChange' && readTrigger(node).to.some((to) => to === 'value' || to === 'name'));
  if (waitsForWords && labelShows(control) === 'nameValue') fields['Text.shows'] = 'nameValue';

  return {
    preset: cleanPreset({
      format: PRESET_FORMAT,
      version: PRESET_FORMAT_VERSION,
      id,
      name: name || chosen[0],
      category,
      tags,
      size: chosen.length > 1 ? 'recipe' : 'effect',
      colours: keepColours ? 'keep' : 'control',
      revision,
      animations,
      states,
      fields,
    }),
  };
}

// --- What it needs, and what it goes on ---------------------------------------------------------

/** What a control must have for a preset to work on it: parts, sections, states. */
export function presetNeeds(preset) {
  const parts = new Set();
  const sections = new Set(['Animations']);
  for (const node of Object.values(preset?.animations ?? {})) {
    for (const target of node.targets ?? []) {
      const path = String(target?.path ?? '');
      if (path.startsWith('Parts.')) parts.add(path.split('.')[1]);
      else if (path.startsWith('Background.')) sections.add('Background');
      else if (path === 'Text' || path.startsWith('Text.')) sections.add('Text');
    }
  }
  for (const [part, patch] of Object.values(preset?.states ?? {}).flatMap((state) => Object.entries(state.patches?.parts ?? {}))) {
    if (patch && Object.keys(patch).length) parts.add(part);
  }
  for (const path of Object.keys(preset?.fields ?? {})) {
    if (path.startsWith('Text.')) sections.add('Text');
    if (path.startsWith('Meter.')) sections.add('Meter');
    if (path.startsWith('Display.')) sections.add('Display');
    if (path.startsWith('Keyboard.')) sections.add('Keyboard');
    if (path.startsWith('Pixel.')) sections.add('Pixel');
    if (path.startsWith('Envelope.')) sections.add('Envelope');
    if (path.startsWith('Joystick.')) sections.add('Joystick');
    if (path.startsWith('StepSequencer.')) sections.add('StepSequencer');
    if (path.startsWith('Ribbon.')) sections.add('Ribbon');
    if (path.startsWith('DrumPads.')) sections.add('DrumPads');
    if (path.startsWith('Crossfader.')) sections.add('Crossfader');
    if (path.startsWith('ChordPad.')) sections.add('ChordPad');
    if (path.startsWith('Arp.')) sections.add('Arp');
    if (path.startsWith('NoteRibbon.')) sections.add('NoteRibbon');
    if (path.startsWith('Transport.')) sections.add('Transport');
    if (path.startsWith('Matrix.')) sections.add('Matrix');
    if (path.startsWith('Looper.')) sections.add('Looper');
    if (path.startsWith('Macro.')) sections.add('Macro');
    if (path.startsWith('Turing.')) sections.add('Turing');
    if (path.startsWith('Recorder.')) sections.add('Recorder');
    if (path.startsWith('Orbit.')) sections.add('Orbit');
    if (path.startsWith('Kinetic.')) sections.add('Kinetic');
    if (path.startsWith('Constellation.')) sections.add('Constellation');
    if (path.startsWith('Timbre.')) sections.add('Timbre');
    if (path.startsWith('Router.')) sections.add('Router');
    if (path.startsWith('Phrase.')) sections.add('Phrase');
    if (path.startsWith('Setlist.')) sections.add('Setlist');
    if (path.startsWith('Harmoniser.')) sections.add('Harmoniser');
    if (path.startsWith('SplitZone.')) sections.add('SplitZone');
    if (path.startsWith('Constraint.')) sections.add('Constraint');
    if (path.startsWith('Numpad.')) sections.add('Numpad');
    if (path.startsWith('Panic.')) sections.add('Panic');
    if (path.startsWith('Label.')) sections.add('Label');
    if (path.startsWith('Combobox.')) sections.add('Combobox');
    if (path.startsWith('Listbox.')) sections.add('Listbox');
    if (path.startsWith('TextInput.')) sections.add('TextInput');
    if (path.startsWith('Spinner.')) sections.add('Spinner');
    if (path.startsWith('Progress.')) sections.add('Progress');
    if (path.startsWith('Shape.')) sections.add('Shape');
    if (path.startsWith('TabContainer.')) sections.add('TabContainer');
    if (path.startsWith('ScrollArea.')) sections.add('ScrollArea');
    if (path.startsWith('Image.')) sections.add('Image');
    if (path.startsWith('Frame.')) sections.add('Frame');
    if (path.startsWith('MenuBar.')) sections.add('MenuBar');
    if (path.startsWith('Curve.')) sections.add('Curve');
    if (path.startsWith('Parts.')) parts.add(path.split('.')[1]);
  }
  const states = Object.keys(preset?.states ?? {});
  return { parts: [...parts].sort(), sections: [...sections].sort(), states };
}

/** The parts a control has, by name: its own, and a choice group's drawn from its rows. */
const partNamesOf = (control) => new Set([...Object.keys(control?._children?.Parts?._children ?? {}), ...choicePartNames(control), ...meterPartNames(control), ...keyboardPartNames(control)]);

/**
 * Why a preset cannot go on this control, or '' when it can. A control without an Animations section
 * (a Label) is given one; a state it needs is made when the control has States to hold it.
 */
export function presetDoesNotFit(preset, control) {
  if (!preset) return 'Nothing to apply.';
  if (!control?._children) return 'Choose a control to put it on.';
  const needs = presetNeeds(preset);
  const missingParts = needs.parts.filter((part) => !partNamesOf(control).has(part));
  if (missingParts.length) return `It moves ${missingParts.length > 1 ? 'parts' : 'a part'} this control does not have: ${missingParts.join(', ')}.`;
  const missingSections = needs.sections.filter((section) => section !== 'Animations' && !control._children[section]);
  if (missingSections.length) return `It animates this control's ${missingSections.join(' and ')}, and it has none.`;
  if (needs.states.length && !control._children.States) return `It plays on ${needs.states.join(', ')}, and this control has no states.`;
  if (Object.values(preset.animations ?? {}).some((node) => node?.kind === 'value') && !controlDrawsValue(control)) {
    return 'It moves what a value draws, and this control draws none: it goes on a knob, a slider, a Macro or a meter.';
  }
  // Only a meter's level clips or crosses a line (keyframeAnimation.js LEVEL_TRIGGER_TYPES): played
  // so on anything else, it would never play.
  if (Object.values(preset.animations ?? {}).some((node) => LEVEL_TRIGGER_TYPES.includes(node?.trigger?.type))
    && !METER_DEVICE_TYPES.has(String(control._children.Core?.controlType ?? ''))) {
    return 'It plays as a meter\'s level clips or crosses a line, and this control is no meter.';
  }
  // Only a keyboard's keys go down and come up (NOTE_TRIGGER_TYPES).
  const isKeyboard = String(control._children.Core?.controlType ?? '') === 'Keyboard';
  if (Object.values(preset.animations ?? {}).some((node) => NOTE_TRIGGER_TYPES.includes(node?.trigger?.type)) && !isKeyboard) {
    return 'It plays as a keyboard\'s keys go down, and this control is no keyboard.';
  }
  // Words are thrown from a knob's or a slider's pointer, from a button's key, or from a meter; a
  // button or a meter throws only words of its own or a count, having no pointer to throw a value from.
  const emits = Object.values(preset.animations ?? {}).filter((node) => node?.kind === 'emit');
  if (emits.length) {
    const type = String(control._children.Core?.controlType ?? '');
    const button = BUTTON_DEVICE_TYPES.has(type);
    const meter = METER_DEVICE_TYPES.has(type);
    // A keyboard throws a note's name from its key, a chord's from its top edge, or words of its own.
    if (isKeyboard) {
      if (emits.some((node) => !['words', 'count', 'note', 'chord'].includes(node.shows))) return 'It throws a value, and a keyboard has none: a note\'s name, a chord\'s, or words of its own go on a keyboard.';
      return wordsNotShown(preset, control);
    }
    if (emits.some((node) => ['note', 'chord'].includes(node.shows))) return 'It throws the names of the notes played, and this control is no keyboard.';
    if (!button && !meter && !isSliderFamily(control)) return 'It throws words from a pointer, a key or a meter, and this control is none of them: it goes on a knob, a slider, a button or a meter.';
    if (button && emits.some((node) => !['words', 'count'].includes(node.shows))) return 'It throws the value, and a button has none to throw: words of its own or a count go on a button.';
    if (meter && emits.some((node) => !['words', 'count'].includes(node.shows))) return 'It throws the value from a pointer, and a meter has none: words of its own or a count go on a meter.';
  }
  return wordsNotShown(preset, control);
}

/**
 * Why a preset that plays on a key's own parts (its lamp, its legend, the key: models/buttonDeviceParts.js)
 * would play on nothing on this button as its set draws it, or ''. `drawn` is the button with its
 * set's design on it (controlSetFamilies.resolveControlForSet): a button keeps its six parts hidden
 * in the document whatever its set draws, so the stored control cannot say. A set that draws a
 * button whole (a flat face, an illustration) draws none of them; one that draws a key may draw it
 * without a lamp. The Components showcase's Button, second half.
 */
export function keyPartsNotDrawn(preset, drawn) {
  if (!BUTTON_DEVICE_TYPES.has(String(drawn?._children?.Core?.controlType ?? ''))) return '';
  const wanted = presetNeeds(preset).parts.filter((part) => BUTTON_DEVICE_PARTS.includes(part));
  if (!wanted.length) return '';
  const names = (list) => list.join(' and ');
  if (!buttonDeviceDrawn(drawn)) return `It plays on the key's ${names(wanted)}, and this button's set draws it whole, with no parts to play on.`;
  const hidden = wanted.filter((part) => drawn._children.Parts?._children?.[part]?.visible !== true);
  return hidden.length ? `It plays on the key's ${names(hidden)}, which this button's set does not draw.` : '';
}

/**
 * Why a preset that plays on a meter's own parts (its lamp, its needle, its scale, every lamp:
 * models/meterDeviceParts.js) would play on nothing on this meter as its set draws it, or ''. As a
 * button's (keyPartsNotDrawn): a meter keeps its parts hidden in the document whatever its set draws.
 * A part the preset turns on itself (`Parts.lamp.visible`, the clip lamp no set draws) is there once
 * it is applied. The Meter, phase 2.
 */
export function meterPartsNotDrawn(preset, drawn) {
  if (!METER_DEVICE_TYPES.has(String(drawn?._children?.Core?.controlType ?? ''))) return '';
  const wanted = presetNeeds(preset).parts.filter((part) => METER_DEVICE_PARTS.includes(part) || part === METER_CELL_PART);
  if (!wanted.length) return '';
  const label = (part) => (part === METER_CELL_PART ? 'every lamp' : part);
  const names = (list) => list.map(label).join(' and ');
  if (!meterDeviceDrawn(drawn)) {
    // Drawn plain (no form, no parts: editor/MeterRenderer.svelte), its LED segments are its lamps.
    const core = drawn._children.Core ?? {};
    const plain = !anatomyForm(core.controlType, core.controlForm);
    const lampsOnly = wanted.every((part) => part === METER_CELL_PART);
    if (plain && lampsOnly && meterPlainLamps(drawn) > 0) return '';
    if (plain && lampsOnly) return 'It plays on every lamp, and this meter is drawn as one bar: give it segments (the Meter tab\'s Segments) and each is a lamp.';
    return `It plays on the meter's ${names(wanted)}, and this meter's set draws it plain, with no parts to play on.`;
  }
  const turnedOn = (part) => preset.fields?.[`Parts.${part}.visible`] === true;
  const hidden = wanted.filter((part) => (part === METER_CELL_PART
    ? !meterDrawsCells(drawn)
    : drawn._children.Parts?._children?.[part]?.visible !== true && !turnedOn(part)));
  if (hidden.length) return `It plays on the meter's ${names(hidden)}, which this meter's set does not draw.`;
  // Words on its scale want the scale's numbers, which no set shows unless the preset turns them on.
  const onScaleWords = Object.values(preset.animations ?? {}).some((node) => node?.kind === 'text' && (node.targets ?? []).some((t) => String(t?.path ?? '') === 'Parts.scale'));
  if (onScaleWords && drawn._children.Parts?._children?.scale?.numerals !== true && preset.fields?.['Parts.scale.numerals'] !== true) {
    return 'It plays on the scale\'s numbers, and this meter\'s scale shows none.';
  }
  return '';
}

/**
 * Why an LCD preset would play on nothing on this display as it is drawn, or '' (the Components
 * showcase's LCD: utils/lcdEffects.js). A backlight effect wants a screen with a backlight, which an
 * OLED, a reflective or a drafting glass has not; a page effect wants pages; a message's flash wants
 * an overlay page to come up.
 */
export function lcdScreenRefuses(preset, drawn) {
  if (String(drawn?._children?.Core?.controlType ?? '') !== 'LcdDisplay') return '';
  const fields = preset?.fields ?? {};
  const display = drawn._children.Display ?? {};
  const asApplied = (key) => (`Display.${key}` in fields ? fields[`Display.${key}`] : display[key]);
  const layouts = Array.isArray(display.layouts) ? display.layouts : [];
  if ((Number(fields['Display.idleDim']) > 0 || fields['Display.messageFlash'] === true) && asApplied('backlightOn') === false) {
    return 'It plays on the backlight, and this display\'s glass has none (an OLED, a reflective or a drafting screen).';
  }
  if (fields['Display.pageEffect'] && fields['Display.pageEffect'] !== 'off' && !layouts.length) {
    return 'It plays as the screen changes page, and this display has no pages: give it layouts (the Display tab\'s Layouts).';
  }
  if (fields['Display.messageFlash'] === true && !(display.pages?.overlays ?? []).length) {
    return 'It flashes as a message comes up, an overlay page, and this display has none: add one under Pages.';
  }
  return '';
}

// The kinds a Pixel Display draws as words, and as a bar (utils/pixelElements.js), literal so this
// file keeps its imports.
const PIXEL_WORD_KINDS = new Set(['static', 'name', 'value', 'pct', 'midiValue', 'note', 'text', 'state', 'edit', 'clock']);
const PIXEL_BAR_KINDS = new Set(['hbar', 'vbar', 'hslider', 'vslider', 'needle']);
const PIXEL_SIGNAL_KINDS = new Set([...PIXEL_BAR_KINDS, 'wave', 'scope', 'value', 'pct', 'midiValue', 'note']);

/**
 * Why a Pixel Display preset would play on nothing on this display as it is drawn, or '' (the
 * Components showcase's Pixel Display: utils/pixelEffects.js): the LCD's three, and the ones its
 * elements answer. A change of words wants words; Every element's settings want an element of the
 * kind they reach; a test signal wants an element with nothing behind it.
 */
export function pixelScreenRefuses(preset, drawn) {
  if (String(drawn?._children?.Core?.controlType ?? '') !== 'PixelDisplay') return '';
  const fields = preset?.fields ?? {};
  const pixel = drawn._children.Pixel ?? {};
  const asApplied = (key) => (`Pixel.${key}` in fields ? fields[`Pixel.${key}`] : pixel[key]);
  const layouts = Array.isArray(pixel.layouts) ? pixel.layouts : [];
  const elements = [...(Array.isArray(pixel.elements) ? pixel.elements : []), ...layouts.flatMap((l) => (Array.isArray(l?.elements) ? l.elements : []))];
  const has = (test) => elements.some((el) => el && el.visible !== false && test(el, String(el.kind ?? '')));
  const on = (key, off = 'off') => key in fields && fields[key] !== off;
  if ((Number(fields['Pixel.idleDim']) > 0 || fields['Pixel.messageFlash'] === true) && asApplied('backlightOn') === false) {
    return 'It plays on the backlight, and this display\'s glass has none (an OLED, a reflective or a drafting screen).';
  }
  if ((on('Pixel.pageEffect') || on('Pixel.layoutTransition', 'none')) && !layouts.length) {
    return 'It plays as the screen changes page, and this display has no pages: give it layouts (the Pixel tab\'s Layouts).';
  }
  if (fields['Pixel.messageFlash'] === true && !(pixel.pages?.overlays ?? []).length) {
    return 'It flashes as a message comes up, an overlay page, and this display has none: add one under Pages.';
  }
  if (on('Pixel.changeEffect') && !has((_, kind) => PIXEL_WORD_KINDS.has(kind))) {
    return 'It plays as an element\'s words change, and this display shows no words: add a text element.';
  }
  if ((fields['Pixel.smoothAll'] === true || fields['Pixel.peakAll'] === true) && !has((_, kind) => PIXEL_BAR_KINDS.has(kind))) {
    return 'It plays on the bars, sliders and needles, and this display has none: add one under Elements.';
  }
  if (fields['Pixel.scrollAll'] === true && !has((el, kind) => PIXEL_WORD_KINDS.has(kind) && Number(el.w) > 0)) {
    return 'It scrolls a line too long for its box, and no element here has one: give a text element a width.';
  }
  if (on('Pixel.testSignal', '') && !has((el, kind) => PIXEL_SIGNAL_KINDS.has(kind) && !el.sourceId)) {
    return 'It moves the elements with nothing behind them, and every element here has a source.';
  }
  return '';
}

/**
 * Why an Envelope preset would play on nothing on this envelope as it is drawn, or '' (the Components
 * showcase's Envelope: utils/envelopeMotion.js). A playhead's look wants a playhead; a stage shown
 * wants the envelope's own run, which has stages; a breath and a loop want a sustain point; a hand's
 * aids want points a hand may drag.
 */
export function envelopeRefuses(preset, drawn) {
  if (String(drawn?._children?.Core?.controlType ?? '') !== 'Envelope') return '';
  const fields = preset?.fields ?? {};
  const env = drawn._children.Envelope ?? {};
  const asApplied = (key) => (`Envelope.${key}` in fields ? fields[`Envelope.${key}`] : env[key]);
  const runs = asApplied('playOn') === 'notes' || asApplied('demo') === true;
  const drawsPlayhead = runs || asApplied('showPlayhead') === true;
  const sets = (key) => key in fields;
  if (['Envelope.trace', 'Envelope.levelLines', 'Envelope.sweepFill'].some(sets) && !drawsPlayhead) {
    return 'It plays on the playhead, and this envelope draws none: give it Run on notes, the Demo or a playhead.';
  }
  if (['Envelope.lightStage', 'Envelope.pointPulse', 'Envelope.sustainBreath', 'Envelope.stageNames'].some(sets) && !runs) {
    return 'It plays as the envelope runs through its stages, and this one does not run: give it Run on notes or the Demo.';
  }
  if ((fields['Envelope.sustainBreath'] === true || fields['Envelope.holdMode'] === 'loop') && !(Number(asApplied('sustainIndex') ?? -1) >= 0)) {
    return 'It plays at the sustain point, and this envelope has none: give it one (Nodes, Sustain).';
  }
  if (['Envelope.growHand', 'Envelope.dragReadout', 'Envelope.dragGuides'].some(sets) && asApplied('editable') === false) {
    return 'It plays as a point is dragged, and this envelope\'s points cannot be: make it editable.';
  }
  return '';
}

/**
 * Why an XY pad preset would play on nothing on this pad as it is drawn, or '' (the Components
 * showcase's XY pad: utils/joystickMotion.js). The corners' wants corners shown; the grid's, a grid;
 * what plays under the hand, a pad a hand may move; a stretch, a hand or a demo to move it fast.
 */
export function joystickRefuses(preset, drawn) {
  if (String(drawn?._children?.Core?.controlType ?? '') !== 'VectorJoystick') return '';
  const fields = preset?.fields ?? {};
  const pad = drawn._children.Joystick ?? {};
  const asApplied = (key) => (`Joystick.${key}` in fields ? fields[`Joystick.${key}`] : pad[key]);
  const sets = (key) => fields[`Joystick.${key}`] === true;
  if (['cornerWeights', 'nearestCorner', 'blendReadout'].some(sets) && asApplied('showCorners') === false) {
    return 'It plays on the corners, and this pad hides them: turn on Corners (Joystick, Corners).';
  }
  if (['litGrid', 'gridRipple'].some(sets) && asApplied('showGrid') === false) {
    return 'It plays on the grid, and this pad draws none: turn on Grid (Joystick, Display).';
  }
  if (['growHand', 'touchRipple', 'heldGlow', 'gridRipple', 'settle', 'throwValues'].some(sets) && asApplied('editable') === false) {
    return 'It plays under the hand, and no hand can move this pad: make it Editable (Joystick).';
  }
  if (sets('stretch') && asApplied('editable') === false && String(asApplied('demo') ?? 'off') === 'off') {
    return 'It plays as the puck moves fast, and nothing moves this one: make it Editable, or give it a Demo.';
  }
  return '';
}

/**
 * Why a Step Sequencer preset would play on nothing on this sequencer as it is drawn, or '' (the
 * Components showcase's Step Sequencer: utils/stepSequencerMotion.js). What plays under the hand wants
 * steps a hand may switch; velocity as height, square cells; a beat flash, beat lines. Nothing is
 * refused for the sequencer's being stopped: Running is as often switched on by its port as saved.
 */
export function stepSequencerRefuses(preset, drawn) {
  if (String(drawn?._children?.Core?.controlType ?? '') !== 'StepSequencer') return '';
  const fields = preset?.fields ?? {};
  const seq = drawn._children.StepSequencer ?? {};
  const asApplied = (key) => (`StepSequencer.${key}` in fields ? fields[`StepSequencer.${key}`] : seq[key]);
  const sets = (key) => fields[`StepSequencer.${key}`] === true;
  if (['stepPop', 'paintTrail'].some(sets) && asApplied('editable') === false) {
    return 'It plays as steps are switched by hand, and this sequencer\'s cannot be: make it Editable (Step Sequencer).';
  }
  if (sets('velocityHeight') && (asApplied('cellForm') ?? 'rect') !== 'rect') {
    return 'It draws cells taller and shorter, and this sequencer\'s are shaped: choose the Original rectangle (Cell shape).';
  }
  const steps = Math.max(1, Math.min(64, Math.round(Number(asApplied('steps') ?? 16) || 16)));
  const every = Math.max(1, Math.min(16, Math.round(Number(asApplied('beatEvery') ?? 4) || 4)));
  if (sets('beatFlash') && every >= steps) {
    return 'It flashes the beat lines, and this sequencer draws none: set Beat line every below its steps.';
  }
  return '';
}

/**
 * Why a pitch or mod wheel preset would play on nothing on this wheel (or touch strip) as it is drawn,
 * or '' (the Components showcase's pitch and mod wheels: utils/wheelMotion.js). What turns a wheel
 * wants a wheel, and a flat one for its ridges; what plays at rest wants a spring to bring it there;
 * semitones want a wheel that bends both ways; what plays under the hand, a hand that may move it.
 */
export function wheelRefuses(preset, drawn) {
  const type = String(drawn?._children?.Core?.controlType ?? '');
  if (!['PitchWheel', 'ModWheel', 'Ribbon'].includes(type)) return '';
  const fields = preset?.fields ?? {};
  const ribbon = drawn._children.Ribbon ?? {};
  const asApplied = (key) => (`Ribbon.${key}` in fields ? fields[`Ribbon.${key}`] : ribbon[key]);
  const sets = (key) => fields[`Ribbon.${key}`] === true;
  const style = String(asApplied('style') ?? 'ribbon');
  if (['rollRidges', 'lift'].some(sets) && style !== 'wheel' && style !== 'wheel3d') {
    return 'It turns a wheel, and this is a flat strip: choose the Wheel style (Ribbon, Style).';
  }
  if (sets('rollRidges') && style === 'wheel3d') return 'The Realistic wheel rolls already.';
  if ((['touchRings', 'fingerTrail', 'touchGlow'].some(sets) || fields['Ribbon.demo'] === 'tap') && (style === 'wheel' || style === 'wheel3d')) {
    return 'It plays where a finger lands on a strip, and this is a wheel: choose the Ribbon style (Ribbon, Style).';
  }
  if (['settle', 'centreLamp', 'detentTick'].some(sets) && wheelRest({ ...ribbon, ...Object.fromEntries(Object.entries(fields).map(([k, v]) => [k.slice('Ribbon.'.length), v])) }) === null) {
    return 'It plays at the wheel\'s rest, and this one stays where it is left: give it a spring (On release).';
  }
  if (fields['Ribbon.readoutUnit'] === 'semitones' && asApplied('bipolar') !== true) {
    return 'It reads a bend in semitones, and this one does not bend both ways: make it Bipolar.';
  }
  if (['lift', 'throwValues'].some(sets) && asApplied('editable') === false) {
    return 'It plays under the hand, and no hand can move this one: make it Editable.';
  }
  return '';
}

/**
 * Why a Drum Pads preset would play on nothing on this grid as it is set up, or '' (the Components
 * showcase's Drum Pads: utils/drumPadMotion.js). What a strike shows wants something to strike the pads:
 * a hand that may play them, or a Demo. A roll's strobe wants something that rolls, a flam's ghost a
 * corner that flams, the snuff two pads that choke each other, the light a velocity that varies, the
 * ticker a header to slide into. A Demo plays rolls, flams, chokes and accents of its own, so with one
 * on, only the header is asked for.
 */
export function drumPadRefuses(preset, drawn) {
  if (String(drawn?._children?.Core?.controlType ?? '') !== 'DrumPads') return '';
  const fields = preset?.fields ?? {};
  const cfg = { ...(drawn._children.DrumPads ?? {}) };
  for (const [path, value] of Object.entries(fields)) if (path.startsWith('DrumPads.')) cfg[path.slice('DrumPads.'.length)] = value;
  const sets = (key) => fields[`DrumPads.${key}`] === true;
  const anyStrike = ['flash', 'ripple', 'press', 'splash', 'velocityLight', 'afterglow', 'heat', 'chokeSnuff', 'rollStrobe',
    'flamFlash', 'nameThrown', 'velocityThrown', 'headerTicker'].some(sets);
  if (!anyStrike) return '';
  if (sets('headerTicker') && cfg.showHeader === false) return 'It slides into the header, and this grid hides it: show the Header (Appearance).';
  const demo = ['rock', 'breakbeat', 'four'].includes(cfg.demo);
  if (demo) return '';
  if (cfg.editable === false) return 'Nothing strikes these pads: no hand may play them and no Demo plays. Make them Editable, or give them a Demo.';
  const corners = cfg.zones === true ? PAD_CORNERS.map((corner) => cornerAction(cfg, corner)) : [];
  const pads = resolveDrumPads(cfg);
  if (sets('rollStrobe') && !(ROLL_MODES.includes(String(cfg.mode ?? 'momentary')) && (pads.some((pad) => pad.roll) || corners.includes('roll')))) {
    return 'Nothing on this grid rolls: give a pad Roll, or a corner the Roll action (and not a one-shot grid).';
  }
  if (sets('flamFlash') && !corners.includes('flam')) return 'Nothing on this grid flams: give a corner the Flam action (Corner zones).';
  if (sets('chokeSnuff') && !pads.some((pad) => chokedBy(pads, pad).length)) return 'No two pads here choke each other: put two in one Choke group.';
  if (sets('velocityLight') && String(cfg.velocityFrom ?? 'fixed') === 'fixed' && !corners.some((action) => ['accent', 'ghost', 'flam', 'roll'].includes(action))) {
    return 'Every strike here is as hard as the next: take the velocity from where the pad is struck (Velocity from).';
  }
  return '';
}

/**
 * Why a Crossfader preset would play on nothing on this fader as it is set up, or '' (the Components
 * showcase's Crossfader: utils/crossfaderMotion.js). A snap wants a centre detent to snap into, a
 * settle a spring to bring it to rest, and what plays under the hand a hand that may move it.
 */
export function crossfaderRefuses(preset, drawn) {
  if (String(drawn?._children?.Core?.controlType ?? '') !== 'Crossfader') return '';
  const fields = preset?.fields ?? {};
  const cfg = { ...(drawn._children.Crossfader ?? {}) };
  for (const [path, value] of Object.entries(fields)) if (path.startsWith('Crossfader.')) cfg[path.slice('Crossfader.'.length)] = value;
  const sets = (key) => fields[`Crossfader.${key}`] === true;
  if (sets('detentSnap') && !(Number(cfg.detent) > 0)) return 'It plays at the centre detent, and this fader has none: give it a Detent.';
  if (sets('settle') && crossfaderRest(cfg) === null) return 'It plays as the spring brings it to rest, and this fader stays where it is left: give it a spring (On release).';
  if (['lift', 'settle'].some(sets) && cfg.editable === false) return 'It plays under the hand, and no hand can move this one: make it Editable.';
  return '';
}

/**
 * Why a Chord Pad or Arp preset would play on nothing on this control as it is set up, or '' (the
 * Components showcase's Chord Pad and Arp: utils/chordArpMotion.js). The needle wants the wheel, the
 * strum and the lines the piano strip, a numeral a pad of chords; what plays as a chord is taken wants a
 * hand that may play the pad or a Demo that does; what plays as a step is walked, a Run or a Demo.
 */
export function chordArpRefuses(preset, drawn) {
  const type = String(drawn?._children?.Core?.controlType ?? '');
  const fields = preset?.fields ?? {};
  if (type === 'ChordPad') {
    const cfg = { ...(drawn._children.ChordPad ?? {}) };
    for (const [path, value] of Object.entries(fields)) if (path.startsWith('ChordPad.')) cfg[path.slice('ChordPad.'.length)] = value;
    const sets = (key) => fields[`ChordPad.${key}`] === true;
    if (sets('needle') && String(cfg.layout ?? 'wheel') !== 'wheel') return 'It turns a needle in the circle of fifths, and this pad is a grid: choose the Wheel layout.';
    if (['strumLight', 'voiceLines'].some(sets) && cfg.showPiano === false) return 'It plays on the piano strip, and this pad hides it: show the Piano.';
    if (sets('romanThrown') && String(cfg.mode ?? 'chords') === 'notes') return 'It throws a chord\'s numeral, and this pad plays single notes: choose Chords.';
    const byHand = ['bloom', 'strumLight', 'needle', 'voiceLines', 'chordThrown', 'romanThrown'].some(sets);
    if (byHand && cfg.editable === false && cfg.demo !== 'progression') return 'Nothing plays this pad: no hand may play it and no Demo does. Make it Editable, or give it a Demo.';
    return '';
  }
  if (type === 'Arp') {
    const cfg = { ...(drawn._children.Arp ?? {}) };
    for (const [path, value] of Object.entries(fields)) if (path.startsWith('Arp.')) cfg[path.slice('Arp.'.length)] = value;
    const walks = ['glide', 'comet', 'stepPop', 'gateLight', 'noteThrown'].some((key) => fields[`Arp.${key}`] === true);
    if (walks && cfg.running === false && cfg.demo !== 'walk') return 'Nothing walks this Arp: run it, or give it a Demo.';
    return '';
  }
  return '';
}

/**
 * Why a Note Ribbon preset would play on nothing on this strip as it is set up, or '' (the Components
 * showcase's Note Ribbon: utils/noteRibbonMotion.js). The pull wants zones to pull to, which a gliding
 * strip has none of; what the touch shows wants a hand that may play the strip or a Demo that does. The
 * scale's degrees are drawn whether anything plays or not.
 */
export function noteRibbonRefuses(preset, drawn) {
  if (String(drawn?._children?.Core?.controlType ?? '') !== 'NoteRibbon') return '';
  const fields = preset?.fields ?? {};
  const cfg = { ...(drawn._children.NoteRibbon ?? {}) };
  for (const [path, value] of Object.entries(fields)) if (path.startsWith('NoteRibbon.')) cfg[path.slice('NoteRibbon.'.length)] = value;
  const sets = (key) => fields[`NoteRibbon.${key}`] === true;
  if (sets('snapPull') && String(cfg.mode ?? 'snap') === 'glide') return 'It pulls the touch to a zone\'s centre, and this strip glides between them: choose Scale snap or Chromatic.';
  const byTouch = ['zoneGlow', 'trail', 'ripple', 'lift', 'noteThrown', 'interval', 'afterglow', 'pitchBubble', 'snapPull'].some(sets);
  if (byTouch && cfg.editable === false && !['melody', 'glide', 'arpeggio'].includes(cfg.demo)) {
    return 'Nothing plays this strip: no hand may play it and no Demo does. Make it Editable, or give it a Demo.';
  }
  return '';
}

/**
 * Why a Transport preset would play on nothing on this transport as it is set up, or '' (the Components
 * showcase's Transport: utils/transportMotion.js). The loop sweep wants a loop the transport keeps (not
 * one an outside clock owns), the count-in a count-in (or the Demo that counts one in), the swing lean a
 * swing, the bar's roll the readout it rolls. The beat shows whatever runs the clock: Play, a script, a
 * host, the Demo.
 */
export function transportRefuses(preset, drawn) {
  if (String(drawn?._children?.Core?.controlType ?? '') !== 'Transport') return '';
  const fields = preset?.fields ?? {};
  const cfg = { ...(drawn._children.Transport ?? {}) };
  for (const [path, value] of Object.entries(fields)) if (path.startsWith('Transport.')) cfg[path.slice('Transport.'.length)] = value;
  const sets = (key) => fields[`Transport.${key}`] === true;
  const source = String(cfg.source ?? 'internal');
  if (sets('loopSweep') && (cfg.loopEnabled !== true || source !== 'internal')) {
    return source !== 'internal' ? 'It sweeps the loop, and this transport follows another clock, which owns the position.' : 'It sweeps the loop, and this transport has none: turn on its Loop.';
  }
  if (sets('countInThrown') && !(Number(cfg.countInBars) > 0) && cfg.demo !== 'countin') return 'It throws the count-in, and this transport counts none in: give it a Count-in.';
  if (sets('swingLean') && !(Number(cfg.swing) > 0)) return 'It shows the swing, and this transport plays straight: give it Swing.';
  if (sets('barOdometer') && cfg.showPosition === false) return 'It rolls the bar over in the readout, and this transport hides it: show the Position.';
  return '';
}

/**
 * Why a Matrix preset would play on nothing on this matrix as it is set up, or '' (the Components
 * showcase's Matrix: utils/matrixMotion.js). What plays under the hand wants a hand that may drag a cell;
 * the sums and the sources' pulses want the labels they sit beside. The routes, the glow and the flash
 * show whatever moves the amounts: a hand, a script, the synth, the Demo.
 */
export function matrixRefuses(preset, drawn) {
  if (String(drawn?._children?.Core?.controlType ?? '') !== 'Matrix') return '';
  const fields = preset?.fields ?? {};
  const cfg = { ...(drawn._children.Matrix ?? {}) };
  for (const [path, value] of Object.entries(fields)) if (path.startsWith('Matrix.')) cfg[path.slice('Matrix.'.length)] = value;
  const sets = (key) => fields[`Matrix.${key}`] === true;
  if (['valueThrown', 'activeHalo'].some(sets) && cfg.editable === false) return 'It plays under the hand, and no hand can change this matrix: make it Editable.';
  if (['destinationSum', 'sourcePulse'].some(sets) && cfg.showLabels === false) return 'It sits beside the labels, and this matrix hides them: show the Labels.';
  return '';
}

/**
 * Why a Numpad preset would play on nothing on this pad as it is set up, or '' (the Components showcase's
 * Numpad: utils/numpadMotion.js). What plays as keys are pressed wants presses: the pad Editable, or a Demo
 * typing; what is drawn in the readout wants it shown; the roll wants the committed value shown after Enter
 * (a blank placeholder clears it).
 */
export function numpadRefuses(preset, drawn) {
  if (String(drawn?._children?.Core?.controlType ?? '') !== 'Numpad') return '';
  const fields = preset?.fields ?? {};
  const cfg = { ...(drawn._children.Numpad ?? {}) };
  for (const [path, value] of Object.entries(fields)) if (path.startsWith('Numpad.')) cfg[path.slice('Numpad.'.length)] = value;
  const sets = (key) => fields[`Numpad.${key}`] === true;
  const pressed = cfg.editable !== false || ['type', 'mistype'].includes(cfg.demo);
  if (['pressFlash', 'keyRipple', 'digitFlight', 'cursor', 'commitFlash', 'valueRoll'].some(sets) && !pressed) {
    return 'It plays as keys are pressed, and this pad takes no presses: make it Editable, or give it a Demo.';
  }
  if (['digitFlight', 'cursor', 'commitFlash', 'valueRoll', 'rangeBar'].some(sets) && cfg.showDisplay === false) return 'It is drawn in the readout, and this pad hides it: show the Display.';
  if (sets('valueRoll') && cfg.placeholder === 'blank') return 'It rolls the committed value in, and this readout goes blank after Enter: set the Placeholder to Value.';
  return '';
}

/**
 * Why a Group or Container preset would play on nothing on this one as it is set up, or '' (the Components
 * showcase's Group and Container: utils/frameMotion.js). What plays on what it holds wants something in it.
 */
export function frameRefuses(preset, drawn) {
  if (!['Group', 'Container'].includes(String(drawn?._children?.Core?.controlType ?? ''))) return '';
  const fields = preset?.fields ?? {};
  const inside = fields['Frame.cascade'] === true || (fields['Frame.demo'] && fields['Frame.demo'] !== 'off');
  const holds = Object.values(drawn._children.Children?._children ?? {}).some((child) => child?._children?.Core);
  if (inside && !holds) return 'It plays on what is inside, and this one holds nothing: put controls in it.';
  return '';
}

/**
 * Why an Image preset would play on nothing on this one as it is set up, or '' (the Components showcase's
 * Image: utils/imageMotion.js). All of it plays on the picture: an Image with none has nothing to move.
 */
export function imageRefuses(preset, drawn) {
  if (String(drawn?._children?.Core?.controlType ?? '') !== 'Image') return '';
  const fields = preset?.fields ?? {};
  const any = ['drift', 'develop', 'reveal', 'sheen', 'tilt'].some((key) => fields[`Image.${key}`] === true)
    || (fields['Image.demo'] && fields['Image.demo'] !== 'off');
  if (any && !imageHasPicture(drawn)) return 'It plays on the picture, and this one has none: choose an image (Background, Fill).';
  return '';
}

/**
 * Why a Scroll area preset would play on nothing on this one as it is set up, or '' (the Components showcase's
 * Scroll area: utils/scrollMotion.js). What plays as the content scrolls wants content past an edge, along a
 * way it scrolls; the thumb's light wants a scrollbar to draw on.
 */
export function scrollRefuses(preset, drawn) {
  if (String(drawn?._children?.Core?.controlType ?? '') !== 'ScrollArea') return '';
  const fields = preset?.fields ?? {};
  const on = (key) => fields[`ScrollArea.${key}`] === true;
  const any = ['glide', 'bounce', 'edgeFade', 'thumbGlow', 'readout', 'hint'].some(on)
    || (fields['ScrollArea.demo'] && fields['ScrollArea.demo'] !== 'off');
  if (!any) return '';
  const t = drawn._children.Transform ?? {};
  const geom = scrollGeometry(t.width, t.height, drawn);
  const axis = drawn._children.ScrollArea?.direction === 'horizontal' ? 'showX' : 'showY';
  if (!geom[axis]) return 'It plays as the content scrolls, and all of this one\'s fits: put something past its edge.';
  if (on('thumbGlow') && !(geom.bar > 0)) return 'It lights the scrollbar, and this one draws none: turn up Scrollbar (Scrolling).';
  return '';
}

/**
 * Why a Tab container preset would play on nothing on this one as it is set up, or '' (the Components
 * showcase's Tab container: utils/tabMotion.js). What plays as the page changes wants more than one page;
 * what plays on the strip wants a strip; the sliding bar wants a tab per page, not one button stepping
 * through them.
 */
export function tabRefuses(preset, drawn) {
  if (String(drawn?._children?.Core?.controlType ?? '') !== 'TabContainer') return '';
  const fields = preset?.fields ?? {};
  const tc = drawn._children.TabContainer ?? {};
  const on = (key) => fields[`TabContainer.${key}`] === true;
  const pages = Array.isArray(tc.pages) && tc.pages.length ? tc.pages.length : 1;
  const pageWise = ['indicator', 'tabFlash', 'tabRipple', 'pageSlide', 'pageFade', 'nameThrown', 'pageDots'].some(on)
    || (fields['TabContainer.demo'] && fields['TabContainer.demo'] !== 'off');
  if (pageWise && pages < 2) return 'It plays as the page changes, and this one has one page: add a page (Pages).';
  if (['indicator', 'tabFlash', 'tabRipple'].some(on) && tc.showStrip === false) {
    return 'It plays on the tab strip, and this one hides it: turn on Tab strip (Pages).';
  }
  if (on('indicator') && tc.cycleButton === true) {
    return 'It slides between the tabs, and this strip draws one button that steps through the pages.';
  }
  return '';
}

/**
 * Why a Curve Display preset would play on nothing on this display as it is set up, or '' (the Components
 * showcase's Curve Display: utils/curveMotion.js). What only a filter, an equaliser or a waveform can show
 * wants the display to draw that; what plays under the hand wants a dot a hand can take.
 */
const CURVE_MODE_WORDS = { filter: 'a filter', eq: 'an equaliser', wave: 'a waveform' };
const CURVE_MODE_LABELS = { filter: 'One filter', eq: 'Equaliser', wave: 'Waveform' };
export function curveRefuses(preset, drawn) {
  if (String(drawn?._children?.Core?.controlType ?? '') !== 'CurveDisplay') return '';
  const fields = preset?.fields ?? {};
  const cfg = drawn._children.Curve ?? {};
  const mode = curveMode(cfg);
  const on = (key) => fields[`Curve.${key}`] === true;
  const wants = CURVE_FILTER_SWITCHES.some(on) ? 'filter'
    : CURVE_EQ_SWITCHES.some(on) ? 'eq'
      : CURVE_WAVE_SWITCHES.some(on) ? 'wave'
        : (CURVE_DEMO_MODE[fields['Curve.demo']] ?? '');
  if (wants && wants !== mode) {
    return `It plays on ${CURVE_MODE_WORDS[wants]}, and this display draws ${CURVE_MODE_WORDS[mode]}: set Draws to ${CURVE_MODE_LABELS[wants]}.`;
  }
  if (CURVE_HAND_SWITCHES.some(on) || on('gainThrown')) {
    if (cfg.editable === false) return 'It plays under the hand, and no hand can move this one: make it Editable.';
    if (cfg.showDot === false) return 'It plays on the dot, and this display shows none: turn Dot on.';
  }
  return '';
}

/**
 * Why a Menu Bar preset would play on nothing on this one as it is set up, or '' (the Components showcase's
 * Menu Bar: utils/menuBarMotion.js). What plays on a title wants a title; the Demo's turn wants two; the
 * sliding line would sit under a lit title the bar already underlines.
 */
export function menuBarRefuses(preset, drawn) {
  if (String(drawn?._children?.Core?.controlType ?? '') !== 'MenuBar') return '';
  const fields = preset?.fields ?? {};
  const on = (key) => fields[`MenuBar.${key}`] === true;
  const bar = readMenuBar(drawn._children.MenuBar);
  const titles = barTitles(bar.rows).filter((title) => !title.separator && title.enabled).length;
  const tour = fields['MenuBar.demo'] && fields['MenuBar.demo'] !== 'off';
  if ((['indicator', 'titleFlash', 'titleRipple'].some(on) || tour) && titles < 1) {
    return 'It plays on the titles, and this bar has none that can be picked: add a title (Menu bar).';
  }
  if (tour && titles < 2) return 'It lights the titles in turn, and this bar has one that can be picked: add a title (Menu bar).';
  if (on('indicator') && bar.titleStyle === 'underline') {
    return 'It slides a line under the title lit, and this bar already underlines it: pick another Lit title (Menu bar).';
  }
  return '';
}

/**
 * Why a Shape preset would play on nothing on this one as it is set up, or '' (the Components showcase's
 * Shape: utils/shapeMotion.js). What spreads from an outline, glows about it or changes its kind wants an
 * outline: a line has none.
 */
export function shapeRefuses(preset, drawn) {
  if (String(drawn?._children?.Core?.controlType ?? '') !== 'Shape') return '';
  const fields = preset?.fields ?? {};
  const kind = String(drawn._children.Shape?.kind ?? 'rectangle');
  if (kind === 'line' && (['ripple', 'glow'].some((key) => fields[`Shape.${key}`] === true) || (fields['Shape.demo'] && fields['Shape.demo'] !== 'off'))) {
    return 'It plays about an outline, and a line has none: choose another Kind (Shape).';
  }
  return '';
}

/**
 * Why a Progress bar preset would play on nothing on this one as it is set up, or '' (the Components
 * showcase's Progress bar: utils/progressMotion.js). What is drawn on the fill wants the bar's own fill, not
 * a set's device; the percentage rides along a bar laid across; and a Demo is a test signal's level, which a
 * bar fed by a control (its source) never shows.
 */
export function progressRefuses(preset, drawn) {
  if (String(drawn?._children?.Core?.controlType ?? '') !== 'ProgressBar') return '';
  const fields = preset?.fields ?? {};
  const meter = drawn._children.Meter ?? {};
  // Drawn on the bar's own fill: a set that draws the bar as a device (its parts) has no such fill.
  if (['stripes', 'shimmer', 'doneFlash', 'milestones', 'percent'].some((key) => fields[`Progress.${key}`] === true) && meterDeviceDrawn(drawn)) {
    return 'It is drawn on the bar\'s own fill, and this set draws the bar as a device: choose Original parts (Core, Form).';
  }
  if (fields['Progress.percent'] === true && String(meter.orientation ?? 'horizontal') === 'vertical') {
    return 'It rides along a bar laid across, and this one stands up: set the Orientation to Horizontal (Meter).';
  }
  const demo = fields['Progress.demo'];
  if (demo && demo !== 'off' && meter.valueSourceId) return 'It fills the bar by itself, and this one shows a control\'s value: clear its Source (Meter).';
  return '';
}

/**
 * Why a Number or a Range preset would play on nothing on this one as it is set up, or '' (the Components
 * showcase's Number and Range: utils/spinnerMotion.js). A Demo and the bar want room between Min and Max.
 */
export function spinnerRefuses(preset, drawn) {
  if (!['Number', 'Range'].includes(String(drawn?._children?.Core?.controlType ?? ''))) return '';
  const fields = preset?.fields ?? {};
  const b = drawn._children.Behavior ?? {};
  const room = Number(b.max ?? 100) - Number(b.min ?? 0);
  const step = Math.abs(Number(b.step ?? 1)) || 1;
  const demo = fields['Spinner.demo'];
  if (((demo && demo !== 'off') || fields['Spinner.rangeBar'] === true) && !(room >= 2 * step)) {
    return 'It moves the value between Min and Max, and this one has no room: widen Min to Max (Behavior).';
  }
  return '';
}

/**
 * Why a Text input preset would play on nothing on this one as it is set up, or '' (the Components
 * showcase's Text input: utils/textInputMotion.js). What plays as a hand types wants a field a hand can
 * type in, or a Demo typing; the floated name wants a name (a placeholder) to float.
 */
export function textInputRefuses(preset, drawn) {
  if (String(drawn?._children?.Core?.controlType ?? '') !== 'TextInput') return '';
  const fields = preset?.fields ?? {};
  const cfg = { ...(drawn._children.TextInput ?? {}) };
  for (const [path, value] of Object.entries(fields)) if (path.startsWith('TextInput.')) cfg[path.slice('TextInput.'.length)] = value;
  const sets = (key) => fields[`TextInput.${key}`] === true;
  const typeable = drawn._children.Behavior?.keyboardEnabled !== false && drawn._children.Behavior?.focusable !== false;
  if (['focusRing', 'focusLine', 'keyFlash', 'commitFlash'].some(sets) && !typeable && (cfg.demo ?? 'off') === 'off') {
    return 'It plays as a hand types in the field, and no hand can: let it take the keyboard (Behavior), or give it a Demo.';
  }
  if (sets('floatLabel') && !String(drawn._children.Text?.content ?? '').trim()) return 'It floats the field\'s name above it, and this field has none: give it a placeholder (Text).';
  return '';
}

/**
 * Why a Listbox preset would play on nothing on this one as it is set up, or '' (the Components showcase's
 * Listbox: utils/listboxMotion.js). What plays under the pointer wants the hover highlight on, and the Icon
 * reveal rows with icons; a Demo picks one row, which a multi-select list does not; the selection glide is a
 * single selection's too.
 */
export function listboxRefuses(preset, drawn) {
  if (String(drawn?._children?.Behavior?.buttonType ?? '') !== 'listbox') return '';
  const fields = preset?.fields ?? {};
  const cfg = drawn._children.Listbox ?? {};
  const hover = fields['Listbox.hoverAnim'];
  if (hover && hover !== 'none' && cfg.hoverHighlight === false) return 'It plays on the row under the pointer, and this list does not highlight it: turn Hover on (Listbox, Interaction).';
  const rows = Array.isArray(drawn._children.Value?.rows) ? drawn._children.Value.rows : [];
  if (hover === 'icon' && !rows.some((row) => row?.icon)) return 'It shows each row\'s icon under the pointer, and these rows have none: give the rows Icons (Value).';
  const demo = fields['Listbox.demo'];
  if (((demo && demo !== 'off') || fields['Listbox.selectionAnim'] === true) && cfg.multiSelect === true) {
    return 'It moves one picked row, and this list picks several: turn Multi-select off (Listbox, Selection).';
  }
  return '';
}

/**
 * Why a Combobox preset would play on nothing on this one as it is set up, or '' (the Components showcase's
 * Combobox: utils/comboboxMotion.js). The dots want few enough options to dot; a Demo, two to choose from.
 */
export function comboboxRefuses(preset, drawn) {
  if (String(drawn?._children?.Behavior?.buttonType ?? '') !== 'combobox') return '';
  const fields = preset?.fields ?? {};
  const rows = Array.isArray(drawn._children.Value?.rows) ? drawn._children.Value.rows : [];
  if (fields['Combobox.optionDots'] === true && rows.length > 12) return `It puts a dot for each option, and this one has ${rows.length}: use the Count instead.`;
  const demo = fields['Combobox.demo'];
  if (demo && demo !== 'off' && rows.length < 2) return 'It chooses among the options, and this one has fewer than two: add Options (Value).';
  return '';
}

/**
 * Why a Label preset would play on nothing on this label as it is set up, or '' (the Components showcase's
 * Label: utils/labelMotion.js). What is drawn along the words wants them on a line, not following a curve;
 * a Demo says words of its own, which a label showing a control's name or value cannot.
 */
export function labelRefuses(preset, drawn) {
  if (String(drawn?._children?.Core?.controlType ?? '') !== 'Label') return '';
  const fields = preset?.fields ?? {};
  const text = drawn._children.Text ?? {};
  const sets = (key) => fields[`Label.${key}`] === true;
  const flow = String(text._children?.Position?.flowMode ?? 'rotate');
  if (['inkUnderline', 'marker', 'caret', 'marquee'].some(sets) && flow !== 'rotate') {
    return 'It is drawn along a line of words, and this label\'s follow a curve: set the Flow to Rotate (Text, Position).';
  }
  const demo = fields['Label.demo'];
  if (demo && demo !== 'off' && text.shows) return 'It says words of its own, and this label shows a control\'s: clear what it Shows (Text).';
  return '';
}

/**
 * Why a Constraint preset would play on nothing on this cell as it is set up, or '' (the Components
 * showcase's Constraint: utils/constraintMotion.js). What shows the rule at work (the others pushed, the
 * chain lit, the badge) wants a rule, not Free, and two members for it to link; the stack wants a sum.
 */
export function constraintRefuses(preset, drawn) {
  if (String(drawn?._children?.Core?.controlType ?? '') !== 'Constraint') return '';
  const fields = preset?.fields ?? {};
  const cfg = { ...(drawn._children.Constraint ?? {}) };
  const sets = (key) => fields[`Constraint.${key}`] === true;
  const members = Array.isArray(cfg.members) ? cfg.members : [];
  const mode = String(cfg.mode ?? 'sum');
  if (['pushArrows', 'chainPulse', 'badgeFlash'].some(sets) && (mode === 'free' || members.length < 2)) {
    return members.length < 2 ? 'It shows the rule moving the others, and this cell has one member: add a Member.' : 'It shows the rule moving the others, and this rule links nothing: set a Mode other than Free.';
  }
  if (sets('sumStack') && mode !== 'sum') return 'It stacks the members to their total, and this rule is not a sum: set the Mode to Sum.';
  return '';
}

/**
 * Why a Split Zone preset would play on nothing on this splitter as it is set up, or '' (the Components
 * showcase's Split Zone: utils/splitZoneMotion.js). What shows where a note goes, or what each zone holds,
 * wants a zone on; where a transposed note lands wants a zone that transposes; what marks or drags a split
 * point wants two zones that meet, one ending where the next begins.
 */
export function splitZoneRefuses(preset, drawn) {
  if (String(drawn?._children?.Core?.controlType ?? '') !== 'SplitZone') return '';
  const fields = preset?.fields ?? {};
  const cfg = { ...(drawn._children.SplitZone ?? {}) };
  for (const [path, value] of Object.entries(fields)) if (path.startsWith('SplitZone.')) cfg[path.slice('SplitZone.'.length)] = value;
  const sets = (key) => fields[`SplitZone.${key}`] === true;
  const zones = Array.isArray(cfg.zones) ? cfg.zones : [];
  const on = zones.filter((z) => z?.enabled !== false);
  if (['routeLines', 'bandFlash', 'channelThrown', 'landing', 'zoneTint', 'bandCounts'].some(sets) && !on.length) return 'It shows the zones at work, and no zone here is on: add a Zone, or enable one.';
  if (sets('landing') && !on.some((z) => Math.round(Number(z.transpose) || 0) !== 0)) return 'It marks where a transposed note lands, and no zone here transposes: set a zone\'s Transpose.';
  const meet = zones.some((a) => zones.some((b) => a !== b && Math.round(Number(a?.highNote)) + 1 === Math.round(Number(b?.lowNote))));
  if ((sets('edgeMarks') || fields['SplitZone.demo'] === 'split') && !meet) return 'It is about the split points, and no two zones here meet: make one zone end where the next begins.';
  return '';
}

/**
 * Why a Harmoniser preset would play on nothing on this harmoniser as it is set up, or '' (the Components
 * showcase's Harmoniser: utils/harmoniserMotion.js). What draws the added notes wants a harmony that adds
 * some: a memory shape of one note adds none. Nothing is refused for want of a player: a keyboard plays
 * any harmoniser in Preview.
 */
export function harmoniserRefuses(preset, drawn) {
  if (String(drawn?._children?.Core?.controlType ?? '') !== 'Harmoniser') return '';
  const fields = preset?.fields ?? {};
  const cfg = { ...(drawn._children.Harmoniser ?? {}) };
  const sets = (key) => fields[`Harmoniser.${key}`] === true;
  const shape = Array.isArray(cfg.shape) ? new Set(cfg.shape.map(Number).filter(Number.isFinite)) : new Set([0, 4, 7]);
  const addsNone = cfg.mode === 'memory' && [...shape].filter((s) => s !== 0).length === 0;
  if (['bloom', 'arcs', 'intervals'].some(sets) && addsNone) return 'It draws the notes the harmony adds, and this shape adds none: give the Memory shape more notes.';
  return '';
}

/**
 * Why a Setlist preset would play on nothing on this setlist as it is set up, or '' (the Components
 * showcase's Setlist: utils/setlistMotion.js). What plays as the scene changes wants two scenes and
 * something to change them: a hand (Editable), the pedal, or a Demo; the lamp and the progress want the
 * header; up next wants a scene after this one (or the list to loop); the beat wants a scene with a tempo.
 */
export function setlistRefuses(preset, drawn) {
  if (String(drawn?._children?.Core?.controlType ?? '') !== 'Setlist') return '';
  const fields = preset?.fields ?? {};
  const cfg = { ...(drawn._children.Setlist ?? {}) };
  for (const [path, value] of Object.entries(fields)) if (path.startsWith('Setlist.')) cfg[path.slice('Setlist.'.length)] = value;
  const sets = (key) => fields[`Setlist.${key}`] === true;
  const scenes = Array.isArray(cfg.scenes) ? cfg.scenes : [];
  const changes = ['slide', 'changeFlash', 'nameThrown', 'changeLamp'];
  if ([...changes, 'upNext'].some(sets) && scenes.length < 2) return 'It plays from one scene to the next, and this list has one: add a scene.';
  if (changes.some(sets) && cfg.editable === false && cfg.footEnabled === false && !['step', 'jump'].includes(cfg.demo)) {
    return 'It plays as the scene changes, and nothing changes this one: make it Editable, turn on the footswitch, or give it a Demo.';
  }
  if (['changeLamp', 'progress'].some(sets) && cfg.showHeader === false) return 'It is drawn in the header, and this list hides it: show the Header.';
  if (sets('tempoPulse') && !scenes.some((s) => Number(s?.bpm) > 0)) return 'It beats at the scene\'s tempo, and no scene here has one: give a scene a BPM.';
  return '';
}

/**
 * Why a Phrase preset would play on nothing on this phrase as it is set up, or '' (the Components
 * showcase's Phrase: utils/phraseMotion.js). What plays as the head steps wants the phrase running, or a
 * Demo, which walks a head of its own; the contour wants two notes to join (or a Compose demo painting
 * its own); the bar flash wants more than one bar; the rows' light wants the gutter shown.
 */
export function phraseRefuses(preset, drawn) {
  if (String(drawn?._children?.Core?.controlType ?? '') !== 'Phrase') return '';
  const fields = preset?.fields ?? {};
  const cfg = { ...(drawn._children.Phrase ?? {}) };
  for (const [path, value] of Object.entries(fields)) if (path.startsWith('Phrase.')) cfg[path.slice('Phrase.'.length)] = value;
  const sets = (key) => fields[`Phrase.${key}`] === true;
  const demo = ['compose', 'transpose'].includes(cfg.demo);
  if (['columnGlow', 'noteFlash', 'headTrail', 'noteThrown', 'rowLight', 'barFlash'].some(sets) && cfg.running === false && !demo) {
    return 'It plays as the head steps, and this phrase is stopped: set it Running, or give it a Demo.';
  }
  if (sets('rowLight') && cfg.showGutter === false) return 'It lights the gutter\'s labels, and this phrase hides them: show the Gutter.';
  if (sets('barFlash') && Math.max(1, Math.round(Number(cfg.accentEvery ?? 4))) >= Math.round(Number(cfg.steps ?? 16))) {
    return 'It flashes at each bar, and this phrase is one bar long: set Accent every below its steps.';
  }
  if (sets('contour') && Object.keys(cfg.pattern ?? {}).length < 2 && cfg.demo !== 'compose') return 'It joins the notes, and this pattern has fewer than two: add a note.';
  return '';
}

/**
 * Why a Router preset would play on nothing on this router as it is set up, or '' (the Components
 * showcase's Router: utils/routerMotion.js). The curve's light wants a curve; a node's flash wants a node
 * between the curve's ends; what draws on the lanes wants a destination it sends to. Nothing is refused
 * for want of movement: a real controller moves any router in Preview.
 */
export function routerRefuses(preset, drawn) {
  if (String(drawn?._children?.Core?.controlType ?? '') !== 'Router') return '';
  const fields = preset?.fields ?? {};
  const cfg = { ...(drawn._children.Router ?? {}) };
  for (const [path, value] of Object.entries(fields)) if (path.startsWith('Router.')) cfg[path.slice('Router.'.length)] = value;
  const sets = (key) => fields[`Router.${key}`] === true;
  const curve = Array.isArray(cfg.curve) ? cfg.curve : [];
  if (sets('curveGlow') && curve.length < 2) return 'It lights the curve, and this router has none: add a point.';
  if (sets('nodeFlash') && !curve.some((p) => Number(p?.x) > 0 && Number(p?.x) < 1)) return 'It flashes a node as the input passes it, and this curve has none between its ends: add a point.';
  if (['laneWires', 'peakHold', 'laneGlow'].some(sets) && !(Array.isArray(cfg.destinations) && cfg.destinations.some((d) => d?.enabled !== false))) {
    return 'It draws on the lanes, and this router sends to none: add a Destination, or enable one.';
  }
  return '';
}

/**
 * Why a Timbre preset would play on nothing on this pad as it is set up, or '' (the Components showcase's
 * Timbre: utils/timbreMotion.js). What plays as the puck moves wants something to move it: a hand (the pad
 * Editable) or a Demo; what draws on the anchors wants them shown; the bars want a target to show; the
 * ring wants two anchors to divide it between.
 */
export function timbreRefuses(preset, drawn) {
  if (String(drawn?._children?.Core?.controlType ?? '') !== 'Timbre') return '';
  const fields = preset?.fields ?? {};
  const cfg = { ...(drawn._children.Timbre ?? {}) };
  for (const [path, value] of Object.entries(fields)) if (path.startsWith('Timbre.')) cfg[path.slice('Timbre.'.length)] = value;
  const sets = (key) => fields[`Timbre.${key}`] === true;
  const moved = cfg.editable !== false || ['wander', 'visit'].includes(cfg.demo);
  if (['weightLines', 'anchorSwell', 'nameThrown'].some(sets) && cfg.showAnchors === false) return 'It draws on the anchors, and this pad hides them: show the Anchors.';
  if (['puckTrail', 'puckRipple', 'nameThrown'].some(sets) && !moved) return 'It plays as the puck moves, and nothing moves this one: make it Editable, or give it a Demo.';
  if (sets('targetBars') && !(Array.isArray(cfg.targets) && cfg.targets.length)) return 'It shows what the pad sends, and this one sends to no target: add a Target.';
  if (sets('blendRing') && !(Array.isArray(cfg.anchors) && cfg.anchors.length >= 2)) return 'It divides the ring between the anchors, and this pad has fewer than two: add an Anchor.';
  return '';
}

/**
 * Why a Constellation preset would play on nothing on this map as it is set up, or '' (the Components
 * showcase's Constellation: utils/constellationMotion.js). What plays as the probe moves wants something to
 * move it: its wander, a hand, or a Demo; the weights and the halos draw a blend, and want it morphing; the
 * light along the links wants the links shown.
 */
export function constellationRefuses(preset, drawn) {
  if (String(drawn?._children?.Core?.controlType ?? '') !== 'Constellation') return '';
  const fields = preset?.fields ?? {};
  const cfg = { ...(drawn._children.Constellation ?? {}) };
  for (const [path, value] of Object.entries(fields)) if (path.startsWith('Constellation.')) cfg[path.slice('Constellation.'.length)] = value;
  const sets = (key) => fields[`Constellation.${key}`] === true;
  const moved = cfg.running === true || cfg.editable !== false || ['drift', 'tour'].includes(cfg.demo);
  if (['probeTrail', 'probeRipple', 'recallFlash', 'nameThrown'].some(sets) && !moved) {
    return 'It plays as the probe moves, and nothing moves this one: let it wander, or make it Editable.';
  }
  if (['blendLines', 'weightHalo'].some(sets) && String(cfg.mode ?? 'blend') === 'snap') return 'It draws the blend, and this map recalls the nearest star: set it to Morph.';
  if (sets('linkPulse') && cfg.showLinks === false) return 'It runs along the links, and this map hides them: show the Links.';
  return '';
}

/**
 * Why a Kinetic preset would play on nothing on this box as it is set up, or '' (the Components showcase's
 * Kinetic: utils/kineticMotion.js). What plays as the ball flies wants it flying, or a Demo, which flies a
 * ball of its own; the wall's flash wants the walls shown. What it sends shows wherever the ball is.
 */
export function kineticRefuses(preset, drawn) {
  if (String(drawn?._children?.Core?.controlType ?? '') !== 'Kinetic') return '';
  const fields = preset?.fields ?? {};
  const cfg = { ...(drawn._children.Kinetic ?? {}) };
  for (const [path, value] of Object.entries(fields)) if (path.startsWith('Kinetic.')) cfg[path.slice('Kinetic.'.length)] = value;
  const sets = (key) => fields[`Kinetic.${key}`] === true;
  const demo = ['fling', 'tilt'].includes(cfg.demo);
  if (['squash', 'speedGlow', 'ghosts', 'velocityArrow', 'wallFlash', 'impactRing', 'bounceCount', 'gateLamp'].some(sets) && cfg.running === false && !demo) {
    return 'It plays as the ball flies, and this box is stopped: set it Running.';
  }
  if (sets('wallFlash') && cfg.showWalls === false) return 'It flashes the walls, and this box hides them: show the Walls.';
  return '';
}

/**
 * Why an Orbit preset would play on nothing on this orbit as it is set up, or '' (the Components
 * showcase's Orbit: utils/orbitMotion.js). What plays as the satellites go round wants them going round,
 * or the Speed demo, which turns its own; what lights a ring wants the rings shown; what joins
 * satellites wants two of them, enabled. What each sends shows whatever they do.
 */
export function orbitRefuses(preset, drawn) {
  if (String(drawn?._children?.Core?.controlType ?? '') !== 'Orbit') return '';
  const fields = preset?.fields ?? {};
  const cfg = { ...(drawn._children.Orbit ?? {}) };
  for (const [path, value] of Object.entries(fields)) if (path.startsWith('Orbit.')) cfg[path.slice('Orbit.'.length)] = value;
  const sets = (key) => fields[`Orbit.${key}`] === true;
  if (['pathArc', 'lapFlash', 'hubPulse', 'edgeTicks', 'peakSpark', 'scope', 'lineUp'].some(sets) && cfg.running === false && cfg.demo !== 'speed') {
    return 'It plays as the satellites go round, and this orbit is stopped: set it Running.';
  }
  if (['pathArc', 'lapFlash'].some(sets) && cfg.showRings === false) return 'It lights the rings, and this orbit hides them: show the Rings.';
  const enabled = (Array.isArray(cfg.nodes) ? cfg.nodes : []).filter((node) => node?.enabled !== false).length;
  if (['links', 'lineUp'].some(sets) && enabled < 2) return 'It plays between satellites, and this orbit has fewer than two: add one.';
  return '';
}

/**
 * Why a Recorder preset would play on nothing on this recorder as it is set up, or '' (the Components
 * showcase's Recorder: utils/recorderMotion.js). What plays back wants the recorder playing, or a Demo,
 * which plays its own; what plays as it records wants a hand that may arm it, or the Record demo; the
 * row's light wants the gutter it lights; the count-in wants one to count, or the Record demo, which
 * counts one in. What the take shows at a glance plays on whatever take it has.
 */
export function recorderRefuses(preset, drawn) {
  if (String(drawn?._children?.Core?.controlType ?? '') !== 'Recorder') return '';
  const fields = preset?.fields ?? {};
  const cfg = { ...(drawn._children.Recorder ?? {}) };
  for (const [path, value] of Object.entries(fields)) if (path.startsWith('Recorder.')) cfg[path.slice('Recorder.'.length)] = value;
  const sets = (key) => fields[`Recorder.${key}`] === true;
  const demo = ['play', 'record'].includes(cfg.demo) ? cfg.demo : 'off';
  if (['noteFlash', 'headGlow', 'noteThrown', 'rowLight', 'seamFlash'].some(sets) && cfg.playing === false && demo === 'off') {
    return 'It plays as the take plays back, and this recorder does not play: set it Playing.';
  }
  if (['recPulse', 'inkTip', 'passFade'].some(sets) && cfg.editable === false && demo !== 'record') {
    return 'It plays as a take is recorded, and no hand can arm this recorder: make it Editable.';
  }
  if (sets('rowLight') && cfg.showGutter === false) return 'It lights the gutter\'s names, and this recorder hides them: show the Gutter.';
  if (sets('countInBig') && !(Number(cfg.countIn) > 0) && demo !== 'record') return 'It shows the count-in, and this recorder counts none in: give it a Count-in.';
  return '';
}

/**
 * Why a Turing machine preset would play on nothing on this machine as it is set up, or '' (the
 * Components showcase's Turing machine: utils/turingMotion.js). What plays as the head steps wants a clock
 * that runs; what plays as a step changes wants a loop that may change, or the Drift demo, which changes
 * its own; the gate's light and ring want the gate shown.
 */
export function turingRefuses(preset, drawn) {
  if (String(drawn?._children?.Core?.controlType ?? '') !== 'Turing') return '';
  const fields = preset?.fields ?? {};
  const cfg = { ...(drawn._children.Turing ?? {}) };
  for (const [path, value] of Object.entries(fields)) if (path.startsWith('Turing.')) cfg[path.slice('Turing.'.length)] = value;
  const sets = (key) => fields[`Turing.${key}`] === true;
  if (['headGlow', 'stepFlash', 'headTrail', 'valueThrown', 'loopSeam', 'gateFlash', 'gateRing'].some(sets) && cfg.running === false) {
    return 'It plays as the head steps, and this machine\'s clock is stopped: set it Running.';
  }
  if (['changeFlash', 'changeGhost'].some(sets) && !(Number(cfg.randomness) > 0) && cfg.demo !== 'drift') {
    return 'It plays as a step changes, and this loop is locked: let it evolve (Randomness above 0).';
  }
  if (['gateFlash', 'gateRing'].some(sets) && cfg.showGate === false) return 'It plays on the gate, and this machine hides it: show the Gate.';
  return '';
}

/**
 * Why a Macro preset would play on nothing on this macro as it is set up, or '' (the Components
 * showcase's Macro: utils/macroMotion.js). What plays as a hand lets go wants a hand that may turn it;
 * what plays on the lanes wants them shown; the chevrons want a lane that goes the other way. What the
 * knob shows as it turns plays on whatever turns it: a hand, a script, the Demo.
 */
export function macroRefuses(preset, drawn) {
  if (String(drawn?._children?.Core?.controlType ?? '') !== 'Macro') return '';
  const fields = preset?.fields ?? {};
  const cfg = { ...(drawn._children.Macro ?? {}) };
  for (const [path, value] of Object.entries(fields)) if (path.startsWith('Macro.')) cfg[path.slice('Macro.'.length)] = value;
  const sets = (key) => fields[`Macro.${key}`] === true;
  if (sets('valueThrown') && cfg.editable === false) return 'It plays as a hand lets go, and no hand can turn this macro: make it Editable.';
  const slots = Array.isArray(cfg.slots) ? cfg.slots : [];
  if (['laneFlow', 'cascade', 'reach', 'curveDot', 'wires', 'endFlash', 'reverseMarks'].some(sets) && (cfg.showLanes === false || !slots.length)) {
    return 'It plays on the lanes, and this macro shows none: show the Lanes.';
  }
  if (sets('reverseMarks') && !slots.some((slot) => Number(slot?.depth) < 0)) return 'It marks a lane that goes the other way, and every lane here goes with the knob.';
  return '';
}

/**
 * Why a Looper preset would play on nothing on this looper as it is set up, or '' (the Components
 * showcase's Looper: utils/looperMotion.js). What plays as the loop goes round wants a loop that runs; the
 * trail wants the playhead it follows; what plays under the hand wants a hand that may record. What a take
 * shows as it plays (the bead, the readout, the peaks, the level) plays on whatever takes it has.
 */
export function looperRefuses(preset, drawn) {
  if (String(drawn?._children?.Core?.controlType ?? '') !== 'Looper') return '';
  const fields = preset?.fields ?? {};
  const cfg = { ...(drawn._children.Looper ?? {}) };
  for (const [path, value] of Object.entries(fields)) if (path.startsWith('Looper.')) cfg[path.slice('Looper.'.length)] = value;
  const sets = (key) => fields[`Looper.${key}`] === true;
  if (['lapFlash', 'playheadTrail', 'playedLit', 'lapLamps'].some(sets) && cfg.running === false) return 'It plays as the loop goes round, and this looper\'s loop is stopped: set it Running.';
  if (sets('playheadTrail') && cfg.showPlayhead === false) return 'It follows the playhead, and this looper hides it: show the Playhead.';
  if (['recGlow', 'penTrail', 'takeSwap'].some(sets) && cfg.editable === false) return 'It plays as a take is recorded, and no hand can record on this looper: make it Editable.';
  return '';
}

/**
 * Why a text effect in the preset would play on words this knob does not show (its scale's numbers
 * turned off, say), or ''. Judged as the knob will be once the preset's own fields are set, so a
 * preset that turns the readout on is not refused for its being off.
 */
function wordsNotShown(preset, control) {
  const fields = preset.fields ?? {};
  const asApplied = 'Behavior.showHandleLabels' in fields && control._children.Behavior
    ? { ...control, _children: { ...control._children, Behavior: { ...control._children.Behavior, showHandleLabels: fields['Behavior.showHandleLabels'] } } }
    : control;
  for (const node of Object.values(preset.animations ?? {})) {
    if (node?.kind !== 'text') continue;
    for (const target of node.targets ?? []) {
      const path = String(target?.path ?? '');
      if (!path.startsWith('Parts.')) continue;
      const reason = sliderWordsRefusal(asApplied, path.split('.')[1]);
      if (reason) return reason;
    }
  }
  return '';
}

/** The target paths of a transition, as a set to compare. */
const pathSet = (node) => [...new Set((node?.targets ?? []).map((target) => String(target?.path ?? '')))].sort().join('|');

/**
 * The animation of this control a preset's transition takes the place of: the one of the same name
 * that eases exactly the same things on the same change (`triggersTie`), unless it already follows
 * this preset. A knob's own glides are `pointerSlide` and `rangeSlide`; a Glide or a Spring names
 * its animations so, and means "move the value this way" instead of that glide, not beside it, where
 * the two would tie and the Animation tab would call it a clash. A Spring after a Glide takes the
 * Glide's place the same way. Applying a preset a second time to a control that follows it still
 * adds a copy, and an animation of another name is never taken. Null when there is none.
 */
/** The name of this control's linked copy of `from` in this preset, still as the preset has it, or null. */
function wornCopy(control, presetId, from, node, taken) {
  const own = control?._children?.Animations?._children ?? {};
  return Object.keys(own).find((key) => {
    const link = presetLink(own[key]);
    return !taken.has(key) && link?.id === presetId && link.from === from && presetOverrides(own[key], node).length === 0;
  }) ?? null;
}

function replacedBy(control, from, node, presetId, taken) {
  if (String(node?.kind ?? 'transition') !== 'transition') return null;
  const own = control?._children?.Animations?._children?.[from];
  if (!own || taken.has(from) || String(own.kind ?? 'transition') !== 'transition') return null;
  if (presetLink(own)?.id === presetId) return null;
  return pathSet(own) === pathSet(node) && triggersTie(readTrigger(own), readTrigger(node)) ? from : null;
}

/** The kinds of control a preset goes on, from the types' own defaults. `create(type)` makes one. */
export function presetFitsTypes(preset, types, create) {
  return types.filter((type) => {
    try { return !presetDoesNotFit(preset, create(type)); } catch { return false; }
  });
}

// --- Applying it --------------------------------------------------------------------------------

/**
 * The patch that puts a preset on a control: each animation under a name the control does not use —
 * or in the place of the one it would tie with (`replacedBy`: a knob's own glide, for a Glide) —
 * linked (`preset: { id, revision, from }`) unless `link` is false; each state merged into one the
 * control has — it keeps everything, and gains only the values it does not set already, as the
 * built-in presets merge (a value still at what its type made it with is not set by anyone:
 * authorsStateValue.js) — or made; and the recipe's fields. `{ patch, names }`, or
 * `{ patch: null, reason }`. With `drawn`, the control as its set draws it, a preset on a key's own
 * parts is refused where the set draws none of them (keyPartsNotDrawn).
 */
/**
 * What judges a preset against the control as its set draws it, in turn: each component's own refusal
 * (a key's lamp its set does not draw, a Tab container with one page, an Image with no picture). The
 * first that has a reason is the reason.
 */
const DRAWN_REFUSALS = [
  keyPartsNotDrawn, meterPartsNotDrawn, lcdScreenRefuses, pixelScreenRefuses, envelopeRefuses,
  joystickRefuses, stepSequencerRefuses, wheelRefuses, drumPadRefuses, crossfaderRefuses,
  chordArpRefuses, noteRibbonRefuses, transportRefuses, matrixRefuses, looperRefuses,
  macroRefuses, turingRefuses, recorderRefuses, orbitRefuses, kineticRefuses,
  constellationRefuses, timbreRefuses, routerRefuses, phraseRefuses, setlistRefuses,
  harmoniserRefuses, splitZoneRefuses, constraintRefuses, numpadRefuses, labelRefuses,
  comboboxRefuses, listboxRefuses, textInputRefuses, spinnerRefuses, progressRefuses,
  shapeRefuses, tabRefuses, scrollRefuses, imageRefuses, frameRefuses, menuBarRefuses, curveRefuses,
];

/**
 * Why a preset will not go on this control, in words, or '' when it will: what it needs that the
 * control has not got, then, with `drawn`, what the control as its set draws it refuses. The reason
 * applyPresetPatch gives, without making the patch, so the library can say it of every row before
 * anything is applied.
 */
export function presetRefusal(control, preset, { drawn = null } = {}) {
  const unfit = presetDoesNotFit(preset, control);
  if (unfit || !drawn) return unfit;
  for (const refuses of DRAWN_REFUSALS) {
    const reason = refuses(preset, drawn);
    if (reason) return reason;
  }
  return '';
}

export function applyPresetPatch(control, preset, { link = true, drawn = null } = {}) {
  const reason = presetRefusal(control, preset, { drawn });
  if (reason) return { patch: null, reason };
  const taken = Object.keys(control._children.Animations?._children ?? {});
  const nodes = {};
  const names = [];
  const replaced = new Set();
  // Already wearing it (`worn`): put on again, a linked copy of the same animation of the same preset,
  // unchanged, is put back in its own place, brought up to date, rather than doubled: two copies would
  // play the same thing at once. A copy changed here keeps its changes, and a fresh one goes beside it.
  // Found by the exploratory run, 2026-12-02; decided by the owner.
  const worn = [];
  for (const [from, node] of Object.entries(preset.animations)) {
    const again = link ? wornCopy(control, preset.id, from, node, replaced) : null;
    const instead = again ?? replacedBy(control, from, node, preset.id, replaced);
    if (instead) replaced.add(instead);
    if (again) worn.push(again);
    const name = instead ?? uniqueAnimationName([...taken, ...names], from);
    names.push(name);
    nodes[name] = { ...deepCopy(node), _type: 'Animation', name, ...(link ? { [LINK_KEY]: { id: preset.id, revision: preset.revision, from } } : {}) };
  }
  const patch = { ...animationsPatch(control, nodes) };

  const states = control._children.States?._children ?? {};
  for (const [key, wanted] of Object.entries(preset.states ?? {})) {
    const existingKey = stateKey(states, key);
    const current = existingKey ? deepCopy(states[existingKey]) : null;
    const component = { ...(current?.patches?.component ?? {}) };
    const stateName = existingKey ?? key;
    for (const [path, value] of Object.entries(wanted.patches?.component ?? {})) {
      if (!setByAuthor(control, stateName, component, path)) component[path] = deepCopy(value);
    }
    const parts = { ...(current?.patches?.parts ?? {}) };
    for (const [part, patchValues] of Object.entries(wanted.patches?.parts ?? {})) {
      const merged = { ...(parts[part] ?? {}) };
      for (const [path, value] of Object.entries(patchValues ?? {})) {
        if (!setByAuthor(control, stateName, merged, path, part)) merged[path] = deepCopy(value);
      }
      parts[part] = merged;
    }
    // A choice group's options, all alike: what the state already sets for them is kept.
    const segments = mergedSegments(current?.patches?.segments, wanted.patches?.segments);
    patch[`States.${existingKey ?? key}`] = current
      ? { ...current, patches: { ...(current.patches ?? {}), component, parts, ...(segments ? { segments } : {}) } }
      : {
        _type: 'State',
        name: key,
        group: 'interaction',
        description: `${preset.name} (animation preset).`,
        enabled: true,
        when: deepCopy(wanted.when ?? {}),
        ...(wanted.rule ? { rule: wanted.rule } : {}),
        patches: { component, parts, ...(segments ? { segments } : {}) },
      };
  }
  for (const [path, value] of Object.entries(preset.fields ?? {})) patch[path] = value;
  // Settings have no node to carry a link, so the control records which preset set them, beside its
  // animations (utils/presetSettings.js): what Remove, Revert and a newer revision work from.
  return { patch: link ? withSettingsLink(control, patch, preset) : patch, names, worn };
}

/**
 * A state's options patch (`segments`, choiceGroupStyle.js) with a preset's shared layer laid in:
 * each value the state does not set yet, part by part. Null when the preset brings none.
 */
function mergedSegments(current, wanted) {
  const shared = wanted?.shared;
  if (!shared || typeof shared !== 'object' || !Object.keys(shared).length) return null;
  const out = deepCopy(current && typeof current === 'object' ? current : {});
  out.shared = out.shared && typeof out.shared === 'object' ? out.shared : {};
  for (const [part, values] of Object.entries(shared)) {
    if (!values || typeof values !== 'object') continue;
    const into = out.shared[part] && typeof out.shared[part] === 'object' ? out.shared[part] : {};
    for (const [key, value] of Object.entries(values)) if (into[key] === undefined) into[key] = deepCopy(value);
    out.shared[part] = into;
  }
  return out;
}

// --- Following it -------------------------------------------------------------------------------

/** What an animation node follows, or null. */
export function presetLink(node) {
  const link = node?.[LINK_KEY];
  return link && typeof link === 'object' && typeof link.id === 'string' ? link : null;
}

/** The animation in a preset that a linked node follows. */
export function followedAnimation(node, preset) {
  const link = presetLink(node);
  if (!link || !preset || link.id !== preset.id) return null;
  return preset.animations?.[link.from] ?? null;
}

const settingKeys = (a, b) => [...new Set([...Object.keys(a ?? {}), ...Object.keys(b ?? {})])].filter((key) => !IDENTITY.has(key)).sort();

/** The settings of a linked node that differ from the animation it follows: its overrides. */
export function presetOverrides(node, followed) {
  if (!followed) return [];
  return settingKeys(node, followed).filter((key) => !sameValue(node?.[key], followed?.[key]));
}

/** The node with one override put back to the preset's value. */
export function revertOverride(node, followed, key) {
  const next = deepCopy(node);
  if (followed?.[key] === undefined) delete next[key];
  else next[key] = deepCopy(followed[key]);
  return next;
}

/** The node as the preset has it, still linked: every override gone. */
export function clearOverrides(node, followed) {
  const link = presetLink(node);
  return { ...deepCopy(followed), _type: 'Animation', name: node.name, ...(link ? { [LINK_KEY]: { ...link } } : {}) };
}

/** The node on its own: the same settings, following nothing. */
export function detachNode(node) {
  const { [LINK_KEY]: _link, ...rest } = deepCopy(node);
  return rest;
}

/**
 * A linked node brought up to a preset's new version: every setting it had not overridden against
 * the version it followed (`before`) takes the new one (`after`); its overrides stay.
 */
export function followNewVersion(node, before, after, revision) {
  const overrides = new Set(presetOverrides(node, before));
  const next = deepCopy(node);
  for (const key of settingKeys(before, after)) {
    if (overrides.has(key)) continue;
    if (after?.[key] === undefined) delete next[key];
    else next[key] = deepCopy(after[key]);
  }
  next[LINK_KEY] = { ...presetLink(node), revision };
  return next;
}

/** The preset with one of its animations replaced by a control's version of it: Apply to preset. */
export function presetWithAnimation(preset, from, node) {
  const { [LINK_KEY]: _link, ...settings } = deepCopy(node);
  return cleanPreset({
    ...preset,
    revision: (preset.revision ?? 1) + 1,
    animations: { ...preset.animations, [from]: { ...settings, name: from } },
  });
}

/**
 * Every animation in these controls that follows `before`, brought to `after`: `[{ controlId, name,
 * node }]`, the writes one undo step makes.
 */
export function followersUpdate(controls, before, after) {
  const writes = [];
  for (const control of controls ?? []) {
    const id = control?._children?.Core?.id;
    for (const [name, node] of Object.entries(control?._children?.Animations?._children ?? {})) {
      const link = presetLink(node);
      if (!link || link.id !== after.id) continue;
      const was = before?.animations?.[link.from];
      const now = after.animations?.[link.from];
      if (!now) continue;
      writes.push({ controlId: id, name, node: followNewVersion(node, was ?? now, now, after.revision) });
    }
  }
  return writes;
}

/** The ids of the presets these controls follow: by an animation, or by the settings it set. */
export function presetsInUse(controls) {
  return new Set(presetFollowerCounts(controls).keys());
}

/**
 * How many things in these controls follow each preset: each animation linked to it, and each control
 * whose settings it set (utils/presetSettings.js). `Map(id → count)`.
 */
export function presetFollowerCounts(controls) {
  const counts = new Map();
  for (const control of controls ?? []) {
    for (const node of Object.values(control?._children?.Animations?._children ?? {})) {
      const link = presetLink(node);
      if (link) counts.set(link.id, (counts.get(link.id) ?? 0) + 1);
    }
  }
  for (const [id, count] of settingsFollowerCounts(controls)) counts.set(id, (counts.get(id) ?? 0) + count);
  return counts;
}
