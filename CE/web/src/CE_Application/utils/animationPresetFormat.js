/**
 * animationPresetFormat.js — an animation preset as data: what a .ceanim file and a panel's
 * `animationPresets` hold, checked as it is read, and written back (the Animation Designer's step 4;
 * the model that makes and applies presets is animationPresetModel.js).
 *
 * IT IMPORTS NOTHING, and that is the point of it being a file of its own. The saved document
 * (stores/panelModel.js) reads every preset a panel carries, and the export tools run that code
 * under plain Node on the Windows job (tools/scripts/prepare-export-panel.mjs). The animation model
 * brings the whole interaction runtime with it, which has an import plain Node cannot resolve; when
 * panelModel imported the model, preparing an export failed (exportToolsPlainNode.test.js). So the
 * two things it needed from there are written here, and animationPresetFormat.test.js holds them
 * equal to the model's: the animation kinds, and the rule for an animation's name.
 */

import { PRODUCT_NAME } from '../product.js';

/**
 * The animation kinds a preset may hold: animationModel.js ANIMATION_KINDS, VALUE_KIND (what a
 * knob's value draws, step 6) and EMIT_KIND (words thrown from its pointer, the Components' Knob).
 * A CEditor from before either refuses such a preset, as it should.
 */
export const PRESET_KINDS = Object.freeze(['transition', 'keyframes', 'sequence', 'text', 'value', 'emit']);

/** An animation's name as a path segment: animationModel.js cleanAnimationName. */
export function cleanPresetAnimationName(wanted) {
  return String(wanted ?? '').trim().replace(/[^A-Za-z0-9_]+/g, '');
}

const deepCopy = (value) => (value === undefined ? undefined : JSON.parse(JSON.stringify(value)));

export const PRESET_FORMAT = 'ceditor-animation-preset';
export const PRESET_FORMAT_VERSION = 1;
export const PRESET_FILE_EXTENSION = '.ceanim';
// 'scene' — several controls on one time axis — arrives with panel scenes (step 5).
// 'settings': no animation, only settings — a needle's ballistics (the Meter, phase 2): how it moves
// is a setting of the meter, not something that plays.
export const PRESET_SIZES = ['effect', 'recipe', 'settings'];
export const PRESET_COLOURS = ['keep', 'control'];
export const LINK_KEY = 'preset';

/** The most a preset file may hold: past this, a mistake or not a preset. */
const LIMITS = { animations: 64, bytes: 1024 * 1024, name: 80, category: 40, tags: 12, tag: 24, rule: 200 };

// The numbers a preset may set on a meter, and their ranges.
const METER_FIELD_RANGES = Object.freeze({
  'Meter.riseTime': [0, 5000],
  'Meter.fallTime': [0, 5000],
  'Meter.overshoot': [0, 0.5],
  'Meter.peakHoldMs': [0, 10000],
  'Meter.peakDecayPerSec': [0, 10],
});

// What a preset may set on an LCD (the Components showcase's LCD): its own motion, its graphic
// panel's layer, and its Screen effects (utils/lcdEffects.js). Words, ranges and switches only.
const LCD_FIELD_WORDS = Object.freeze({
  'Display.scroll': ['off', 'left', 'right'],
  'Display.scrollMode': ['loop', 'bounce'],
  'Display.cursor': ['off', 'block', 'underline'],
  'Display.panelType': ['character', 'segment', 'graphic'],
  'Display.animMode': ['off', 'preset'],
  'Display.animPreset': ['wave', 'scanner', 'rain', 'starfield', 'spinner', 'plasma'],
  'Display.powerOn': ['off', 'fade', 'selftest', 'warmup', 'splash'],
  'Display.changeEffect': ['off', 'roll', 'flash', 'type', 'ghost', 'decode'],
  'Display.pageEffect': ['off', 'wipe', 'slide', 'blank', 'dissolve'],
});
const LCD_FIELD_RANGES = Object.freeze({
  'Display.scrollSpeed': [0, 60],
  'Display.scrollRepeat': [0, 99],
  'Display.scrollGap': [0, 16],
  'Display.blinkRate': [60, 5000],
  'Display.animSpeed': [0.1, 5],
  'Display.idleDim': [0, 600],
  'Display.idleLevel': [0, 100],
});
const LCD_FIELD_SWITCHES = Object.freeze(['Display.blink', 'Display.cursorBlink', 'Display.messageFlash']);

// What a preset may set on a Keyboard (the Components showcase's Keyboard): how it plays (latch, the
// scale lock), how a key goes down and lights (utils/keyboardLayout.js keyboardLook), and the notes
// it shows that it did not play (echo, demo). Words, ranges and switches only.
const KEYBOARD_FIELD_WORDS = Object.freeze({
  'Keyboard.scaleLock': ['off', 'quantize', 'refuse'],
  'Keyboard.keyTravel': ['flat', 'dip'],
  'Keyboard.colourBy': ['held', 'velocity', 'pitch'],
  'Keyboard.demo': ['off', 'phrase', 'chords'],
});
const KEYBOARD_FIELD_RANGES = Object.freeze({
  'Keyboard.pressMs': [0, 400],
  'Keyboard.releaseMs': [0, 1200],
  'Keyboard.spring': [0, 1],
  'Keyboard.keyGlow': [0, 1],
  'Keyboard.afterglowMs': [0, 3000],
});
const KEYBOARD_FIELD_SWITCHES = Object.freeze(['Keyboard.latch', 'Keyboard.followPanelKey', 'Keyboard.lightGuide', 'Keyboard.echo', 'Keyboard.showLabels']);

// What a preset may set on a Pixel Display (the Components showcase's Pixel Display): its own layer,
// its page fade, its Screen effects (utils/pixelEffects.js), the settings that reach every element,
// and its test signal. Words, ranges and switches only; literal here, as the LCD's are, so this file
// imports nothing.
const PIXEL_FIELD_WORDS = Object.freeze({
  'Pixel.animMode': ['off', 'preset'],
  'Pixel.animPreset': ['wave', 'scanner', 'rain', 'starfield', 'spinner', 'plasma'],
  'Pixel.layoutTransition': ['none', 'fade', 'slide'],
  'Pixel.powerOn': ['off', 'fade', 'selftest', 'warmup', 'crt', 'splash'],
  'Pixel.changeEffect': ['off', 'roll', 'flash', 'type', 'ghost', 'decode', 'dissolve'],
  'Pixel.pageEffect': ['off', 'wipe', 'blank', 'dissolve', 'pixelate', 'cascade'],
  'Pixel.elementEntry': ['off', 'slide', 'bounce'],
  'Pixel.testSignal': ['', 'program', 'sweep', 'bursts'],
});
const PIXEL_FIELD_RANGES = Object.freeze({
  'Pixel.animSpeed': [0.1, 5],
  'Pixel.transitionMs': [0, 2000],
  'Pixel.idleDim': [0, 600],
  'Pixel.idleLevel': [0, 100],
  'Pixel.afterglowMs': [0, 3000],
});
const PIXEL_FIELD_SWITCHES = Object.freeze([
  'Pixel.animColour', 'Pixel.messageFlash', 'Pixel.refreshRoll', 'Pixel.burnIn',
  'Pixel.scrollAll', 'Pixel.blinkAll', 'Pixel.smoothAll', 'Pixel.peakAll',
]);

// What a preset may set on an Envelope (the Components showcase's Envelope): how it runs on notes,
// how its playhead and stages are drawn, how its shape changes and what helps a hand on it
// (utils/envelopeMotion.js). Words, ranges and switches only.
const ENVELOPE_FIELD_WORDS = Object.freeze({
  'Envelope.playOn': ['off', 'notes'],
  'Envelope.holdMode': ['sustain', 'loop'],
  'Envelope.trace': ['dot', 'comet', 'glow'],
});
const ENVELOPE_FIELD_RANGES = Object.freeze({ 'Envelope.morphMs': [0, 2000] });
const ENVELOPE_FIELD_SWITCHES = Object.freeze([
  'Envelope.showPlayhead', 'Envelope.demo', 'Envelope.legato', 'Envelope.levelLines', 'Envelope.sweepFill',
  'Envelope.lightStage', 'Envelope.pointPulse', 'Envelope.sustainBreath', 'Envelope.stageNames', 'Envelope.ghost',
  'Envelope.drawOn', 'Envelope.pointsIn', 'Envelope.growHand', 'Envelope.dragReadout', 'Envelope.dragGuides',
]);

// What a preset may set on an XY pad (the Components showcase's XY pad): how its puck, trail, field,
// corners and readouts are drawn and whether it runs a demo (utils/joystickMotion.js). Words and
// switches only.
const JOYSTICK_FIELD_WORDS = Object.freeze({
  'Joystick.trailStyle': ['line', 'comet', 'ribbon', 'dots', 'echo', 'ink'],
  'Joystick.demo': ['off', 'circle', 'figure8', 'scribble'],
});
// A Step Sequencer's playhead, its steps as they play, its grid, its words, its edit aids and its demo
// (utils/stepSequencerMotion.js).
const STEP_SEQUENCER_FIELD_WORDS = Object.freeze({
  'StepSequencer.playheadStyle': ['column', 'line', 'ring'],
  'StepSequencer.trigger': ['none', 'flash', 'pop', 'ripple', 'decay'],
});
const STEP_SEQUENCER_FIELD_SWITCHES = Object.freeze([
  'StepSequencer.glide', 'StepSequencer.comet', 'StepSequencer.rowLight', 'StepSequencer.beatFlash',
  'StepSequencer.downbeat', 'StepSequencer.cycleSweep', 'StepSequencer.velocityHeight', 'StepSequencer.stepCount',
  'StepSequencer.notesThrown', 'StepSequencer.barBeat', 'StepSequencer.stepPop', 'StepSequencer.paintTrail',
  'StepSequencer.demo',
]);
// The pitch and mod wheels' (and the touch strip's) wheel, light, readout, trace and demo
// (utils/wheelMotion.js). The readout is a Label's (utils/labelText.js); a readout preset names its unit.
const WHEEL_FIELD_WORDS = Object.freeze({
  'Ribbon.readoutUnit': ['plain', 'semitones', 'midi'],
  'Ribbon.demo': ['off', 'vibrato', 'swell', 'sweep', 'tap'],
});
const WHEEL_FIELD_SWITCHES = Object.freeze([
  'Ribbon.rollRidges', 'Ribbon.settle', 'Ribbon.lift', 'Ribbon.detentTick', 'Ribbon.bendLight', 'Ribbon.fillRail',
  'Ribbon.centreLamp', 'Ribbon.ledLadder', 'Ribbon.throwValues', 'Ribbon.bendArc', 'Ribbon.echo', 'Ribbon.ticks',
  'Ribbon.touchRings', 'Ribbon.fingerTrail', 'Ribbon.touchGlow',
]);
// The Drum Pads' strike, light, roll, words and demo (utils/drumPadMotion.js).
const DRUM_PAD_FIELD_WORDS = Object.freeze({
  'DrumPads.demo': ['off', 'rock', 'breakbeat', 'four'],
});
const DRUM_PAD_FIELD_SWITCHES = Object.freeze([
  'DrumPads.flash', 'DrumPads.ripple', 'DrumPads.press', 'DrumPads.splash', 'DrumPads.velocityLight',
  'DrumPads.afterglow', 'DrumPads.heat', 'DrumPads.chokeSnuff', 'DrumPads.rollStrobe', 'DrumPads.flamFlash',
  'DrumPads.nameThrown', 'DrumPads.velocityThrown', 'DrumPads.headerTicker',
]);
// The Crossfader's handle, blend, words and demo (utils/crossfaderMotion.js). `showGains` is the gain
// meters the Gain meters preset turns on.
const CROSSFADER_FIELD_WORDS = Object.freeze({
  'Crossfader.readout': ['off', 'percent', 'decibels'],
  'Crossfader.demo': ['off', 'sweep', 'cuts', 'drift'],
});
const CROSSFADER_FIELD_SWITCHES = Object.freeze([
  'Crossfader.lift', 'Crossfader.detentSnap', 'Crossfader.settle', 'Crossfader.scratchTrail', 'Crossfader.sideGlow',
  'Crossfader.blendWash', 'Crossfader.cutFlash', 'Crossfader.sideThrown', 'Crossfader.showGains',
]);
// The Chord Pad's chord and words, and the Arp's walk and words, and their demos (utils/chordArpMotion.js).
const CHORD_ARP_FIELD_WORDS = Object.freeze({
  'ChordPad.demo': ['off', 'progression'],
  'Arp.demo': ['off', 'walk'],
});
const CHORD_ARP_FIELD_SWITCHES = Object.freeze([
  'ChordPad.bloom', 'ChordPad.strumLight', 'ChordPad.needle', 'ChordPad.voiceLines', 'ChordPad.chordThrown',
  'ChordPad.romanThrown', 'Arp.glide', 'Arp.comet', 'Arp.stepPop', 'Arp.gateLight', 'Arp.noteThrown',
]);
// The Note Ribbon's touch, notes, glide and demo (utils/noteRibbonMotion.js).
const NOTE_RIBBON_FIELD_WORDS = Object.freeze({
  'NoteRibbon.demo': ['off', 'melody', 'glide', 'arpeggio'],
});
const NOTE_RIBBON_FIELD_SWITCHES = Object.freeze([
  'NoteRibbon.zoneGlow', 'NoteRibbon.trail', 'NoteRibbon.ripple', 'NoteRibbon.lift', 'NoteRibbon.noteThrown',
  'NoteRibbon.scaleDegrees', 'NoteRibbon.interval', 'NoteRibbon.afterglow', 'NoteRibbon.pitchBubble', 'NoteRibbon.snapPull',
]);
// The Transport's beat, position, tempo and demo (utils/transportMotion.js).
const TRANSPORT_FIELD_WORDS = Object.freeze({
  'Transport.demo': ['off', 'run', 'countin'],
});
const TRANSPORT_FIELD_SWITCHES = Object.freeze([
  'Transport.beatFlash', 'Transport.beatLamps', 'Transport.pendulum', 'Transport.downbeatRing', 'Transport.barOdometer',
  'Transport.barProgress', 'Transport.loopSweep', 'Transport.countInThrown', 'Transport.tempoPulse', 'Transport.swingLean',
]);
// A Group's or a Container's frame, inside and demo (utils/frameMotion.js).
const FRAME_FIELD_WORDS = Object.freeze({
  'Frame.demo': ['off', 'spotlight'],
});
const FRAME_FIELD_SWITCHES = Object.freeze(['Frame.trace', 'Frame.brackets', 'Frame.glow', 'Frame.lit', 'Frame.cascade']);
// The Image's picture, light and demo (utils/imageMotion.js).
const IMAGE_FIELD_WORDS = Object.freeze({
  'Image.demo': ['off', 'look'],
});
const IMAGE_FIELD_SWITCHES = Object.freeze(['Image.drift', 'Image.develop', 'Image.reveal', 'Image.sheen', 'Image.tilt']);
// The Scroll area's content, bar and demo (utils/scrollMotion.js).
const SCROLL_FIELD_WORDS = Object.freeze({
  'ScrollArea.demo': ['off', 'browse', 'drift'],
});
const SCROLL_FIELD_SWITCHES = Object.freeze([
  'ScrollArea.glide', 'ScrollArea.bounce', 'ScrollArea.edgeFade', 'ScrollArea.thumbGlow', 'ScrollArea.readout', 'ScrollArea.hint',
]);
// The Tab container's strip, page and demo (utils/tabMotion.js).
const TAB_FIELD_WORDS = Object.freeze({
  'TabContainer.demo': ['off', 'tour'],
});
const TAB_FIELD_SWITCHES = Object.freeze([
  'TabContainer.indicator', 'TabContainer.tabFlash', 'TabContainer.tabRipple', 'TabContainer.pageSlide',
  'TabContainer.pageFade', 'TabContainer.nameThrown', 'TabContainer.pageDots',
]);
// The Menu Bar's titles and demo (utils/menuBarMotion.js).
const MENU_BAR_FIELD_WORDS = Object.freeze({
  'MenuBar.demo': ['off', 'tour'],
});
const MENU_BAR_FIELD_SWITCHES = Object.freeze(['MenuBar.indicator', 'MenuBar.titleFlash', 'MenuBar.titleRipple']);
// The Curve Display's curve, dot, filter, equaliser, waveform and demo (utils/curveMotion.js).
const CURVE_FIELD_WORDS = Object.freeze({
  'Curve.demo': ['off', 'sweep', 'tour', 'cycle'],
});
const CURVE_FIELD_RANGES = Object.freeze({ 'Curve.morphMs': [0, 2000] });
const CURVE_FIELD_SWITCHES = Object.freeze([
  'Curve.drawOn', 'Curve.ghost', 'Curve.lineGlow', 'Curve.growHand', 'Curve.touchRipple', 'Curve.dragGuides',
  'Curve.dragReadout', 'Curve.peakGlow', 'Curve.cutoffLine', 'Curve.stopBand', 'Curve.bandLit', 'Curve.gainThrown',
  'Curve.flatTick', 'Curve.waveScroll', 'Curve.scanDot', 'Curve.levelBreath',
]);
// The Shape's line, body and demo (utils/shapeMotion.js).
const SHAPE_FIELD_WORDS = Object.freeze({
  'Shape.demo': ['off', 'morph'],
});
const SHAPE_FIELD_SWITCHES = Object.freeze([
  'Shape.drawOn', 'Shape.dashMarch', 'Shape.trace', 'Shape.spin', 'Shape.ripple', 'Shape.glow',
]);
// The Progress bar's fill, done and demo (utils/progressMotion.js).
const PROGRESS_FIELD_WORDS = Object.freeze({
  'Progress.demo': ['off', 'load', 'stages'],
});
const PROGRESS_FIELD_SWITCHES = Object.freeze([
  'Progress.stripes', 'Progress.shimmer', 'Progress.doneFlash', 'Progress.milestones', 'Progress.percent',
]);
// The Number's and the Range's step and demo (utils/spinnerMotion.js).
const SPINNER_FIELD_WORDS = Object.freeze({
  'Spinner.demo': ['off', 'count', 'wander'],
});
const SPINNER_FIELD_SWITCHES = Object.freeze([
  'Spinner.fieldFlash', 'Spinner.oldValue', 'Spinner.riseGlow', 'Spinner.stepFlash', 'Spinner.deltaThrown', 'Spinner.rangeBar',
]);
// The Text input's focus, typing and demo (utils/textInputMotion.js).
const TEXT_INPUT_FIELD_WORDS = Object.freeze({
  'TextInput.demo': ['off', 'type', 'words'],
});
const TEXT_INPUT_FIELD_SWITCHES = Object.freeze([
  'TextInput.focusRing', 'TextInput.focusLine', 'TextInput.floatLabel', 'TextInput.keyFlash', 'TextInput.letterCount', 'TextInput.commitFlash',
]);
// The Listbox's hover, selection, rows and demo: its own older settings, and the showcase's
// (utils/listboxMotion.js).
const LISTBOX_FIELD_WORDS = Object.freeze({
  'Listbox.hoverAnim': ['none', 'glow', 'slide', 'scale', 'icon'],
  'Listbox.scrollMode': ['line', 'smooth'],
  'Listbox.demo': ['off', 'browse', 'jump'],
});
const LISTBOX_FIELD_SWITCHES = Object.freeze([
  'Listbox.selectionAnim', 'Listbox.fadeEdges', 'Listbox.pickFlash', 'Listbox.pickPulse', 'Listbox.cascade',
]);
// The Combobox's open, place and demo (utils/comboboxMotion.js).
const COMBOBOX_FIELD_WORDS = Object.freeze({
  'Combobox.demo': ['off', 'step', 'jump'],
});
const COMBOBOX_FIELD_SWITCHES = Object.freeze([
  'Combobox.arrowTurn', 'Combobox.listDrop', 'Combobox.highlightGlide', 'Combobox.pickFlash', 'Combobox.optionDots', 'Combobox.optionCount',
]);
// The Label's ink and demo (utils/labelMotion.js); its Marquee turns the words' wrapping off, one line.
const LABEL_FIELD_WORDS = Object.freeze({
  'Label.demo': ['off', 'words', 'type'],
  'Text.Multiline.wrapMode': ['none'],
});
const LABEL_FIELD_SWITCHES = Object.freeze([
  'Label.inkUnderline', 'Label.marker', 'Label.caret', 'Label.marquee',
]);
// The Panic's alarm, fire and demo (utils/panicMotion.js).
const PANIC_FIELD_WORDS = Object.freeze({
  'Panic.demo': ['off', 'drill'],
});
const PANIC_FIELD_SWITCHES = Object.freeze([
  'Panic.hazard', 'Panic.beacon', 'Panic.scopeTicks', 'Panic.shockwave', 'Panic.channelSweep', 'Panic.sentTick',
]);
// The Numpad's keys, display and demo (utils/numpadMotion.js).
const NUMPAD_FIELD_WORDS = Object.freeze({
  'Numpad.demo': ['off', 'type', 'mistype'],
});
const NUMPAD_FIELD_SWITCHES = Object.freeze([
  'Numpad.pressFlash', 'Numpad.keyRipple', 'Numpad.digitFlight', 'Numpad.cursor', 'Numpad.commitFlash', 'Numpad.valueRoll', 'Numpad.rangeBar',
]);
// The Constraint's rule, bars and demo (utils/constraintMotion.js).
const CONSTRAINT_FIELD_WORDS = Object.freeze({
  'Constraint.demo': ['off', 'drag', 'cycle'],
});
const CONSTRAINT_FIELD_SWITCHES = Object.freeze([
  'Constraint.pushArrows', 'Constraint.sumStack', 'Constraint.chainPulse', 'Constraint.badgeFlash', 'Constraint.ghosts', 'Constraint.driverGlow',
  'Constraint.deltas',
]);
// The Split Zone's route, zones and demo (utils/splitZoneMotion.js).
const SPLIT_ZONE_FIELD_WORDS = Object.freeze({
  'SplitZone.demo': ['off', 'play', 'split'],
});
const SPLIT_ZONE_FIELD_SWITCHES = Object.freeze([
  'SplitZone.routeLines', 'SplitZone.bandFlash', 'SplitZone.channelThrown', 'SplitZone.landing', 'SplitZone.edgeMarks', 'SplitZone.zoneTint',
  'SplitZone.bandCounts',
]);
// The Harmoniser's chord, keys and demo (utils/harmoniserMotion.js).
const HARMONISER_FIELD_WORDS = Object.freeze({
  'Harmoniser.demo': ['off', 'melody', 'scale'],
});
const HARMONISER_FIELD_SWITCHES = Object.freeze([
  'Harmoniser.bloom', 'Harmoniser.arcs', 'Harmoniser.nameThrown', 'Harmoniser.intervals', 'Harmoniser.keyGlow', 'Harmoniser.releaseFade',
  'Harmoniser.noteNames',
]);
// The Setlist's change, ahead and demo (utils/setlistMotion.js).
const SETLIST_FIELD_WORDS = Object.freeze({
  'Setlist.demo': ['off', 'step', 'jump'],
});
const SETLIST_FIELD_SWITCHES = Object.freeze([
  'Setlist.slide', 'Setlist.changeFlash', 'Setlist.nameThrown', 'Setlist.changeLamp', 'Setlist.upNext', 'Setlist.progress', 'Setlist.tempoPulse',
]);
// The Phrase's play, shape and demo (utils/phraseMotion.js).
const PHRASE_FIELD_WORDS = Object.freeze({
  'Phrase.demo': ['off', 'compose', 'transpose'],
});
const PHRASE_FIELD_SWITCHES = Object.freeze([
  'Phrase.columnGlow', 'Phrase.noteFlash', 'Phrase.headTrail', 'Phrase.noteThrown', 'Phrase.contour', 'Phrase.rowLight',
  'Phrase.barFlash', 'Phrase.velocityBars',
]);
// The Router's input, curve, lanes and demo (utils/routerMotion.js).
const ROUTER_FIELD_WORDS = Object.freeze({
  'Router.demo': ['off', 'sweep', 'breath'],
});
const ROUTER_FIELD_SWITCHES = Object.freeze([
  'Router.inputHistory', 'Router.sourceLamp', 'Router.inputValue', 'Router.curveTrace', 'Router.curveGlow',
  'Router.nodeFlash', 'Router.laneWires', 'Router.peakHold', 'Router.laneGlow',
]);
// The Timbre's puck, anchors, output and demo (utils/timbreMotion.js).
const TIMBRE_FIELD_WORDS = Object.freeze({
  'Timbre.demo': ['off', 'wander', 'visit'],
});
const TIMBRE_FIELD_SWITCHES = Object.freeze([
  'Timbre.puckTrail', 'Timbre.puckRipple', 'Timbre.puckTint', 'Timbre.crosshair', 'Timbre.weightLines',
  'Timbre.anchorSwell', 'Timbre.nameThrown', 'Timbre.targetBars', 'Timbre.blendRing',
]);
// The Constellation's probe, stars, output and demo (utils/constellationMotion.js).
const CONSTELLATION_FIELD_WORDS = Object.freeze({
  'Constellation.demo': ['off', 'drift', 'tour'],
});
const CONSTELLATION_FIELD_SWITCHES = Object.freeze([
  'Constellation.probeTrail', 'Constellation.probeRipple', 'Constellation.blendLines', 'Constellation.recallFlash', 'Constellation.twinkle',
  'Constellation.weightHalo', 'Constellation.nameThrown', 'Constellation.targetBars', 'Constellation.linkPulse',
]);
// The Kinetic's ball, walls, output and demo (utils/kineticMotion.js).
const KINETIC_FIELD_WORDS = Object.freeze({
  'Kinetic.demo': ['off', 'fling', 'tilt'],
});
const KINETIC_FIELD_SWITCHES = Object.freeze([
  'Kinetic.squash', 'Kinetic.speedGlow', 'Kinetic.ghosts', 'Kinetic.velocityArrow', 'Kinetic.wallFlash', 'Kinetic.impactRing',
  'Kinetic.bounceCount', 'Kinetic.crosshair', 'Kinetic.speedMeter', 'Kinetic.gateLamp',
]);
// The Orbit's paths, output, links and demo (utils/orbitMotion.js).
const ORBIT_FIELD_WORDS = Object.freeze({
  'Orbit.demo': ['off', 'drag', 'speed'],
});
const ORBIT_FIELD_SWITCHES = Object.freeze([
  'Orbit.pathArc', 'Orbit.lapFlash', 'Orbit.hubPulse', 'Orbit.edgeTicks', 'Orbit.meters', 'Orbit.peakSpark', 'Orbit.shadow',
  'Orbit.scope', 'Orbit.links', 'Orbit.lineUp',
]);
// The Recorder's playback, record, take and demo (utils/recorderMotion.js).
const RECORDER_FIELD_WORDS = Object.freeze({
  'Recorder.demo': ['off', 'play', 'record'],
});
const RECORDER_FIELD_SWITCHES = Object.freeze([
  'Recorder.noteFlash', 'Recorder.headGlow', 'Recorder.noteThrown', 'Recorder.rowLight', 'Recorder.recPulse', 'Recorder.inkTip',
  'Recorder.passFade', 'Recorder.countInBig', 'Recorder.velocityStalks', 'Recorder.contour', 'Recorder.seamFlash',
]);
// The Turing machine's step, chance, gate and demo (utils/turingMotion.js).
const TURING_FIELD_WORDS = Object.freeze({
  'Turing.demo': ['off', 'seed', 'drift'],
});
const TURING_FIELD_SWITCHES = Object.freeze([
  'Turing.headGlow', 'Turing.stepFlash', 'Turing.headTrail', 'Turing.valueThrown', 'Turing.changeFlash', 'Turing.changeGhost',
  'Turing.lockMeter', 'Turing.loopSeam', 'Turing.gateFlash', 'Turing.thresholdLine', 'Turing.gateRing',
]);
// The Macro's knob, lanes, links and demo (utils/macroMotion.js).
const MACRO_FIELD_WORDS = Object.freeze({
  'Macro.demo': ['off', 'sweep', 'recall', 'wander'],
});
const MACRO_FIELD_SWITCHES = Object.freeze([
  'Macro.ringGlow', 'Macro.ringTicks', 'Macro.turnTrail', 'Macro.valueThrown', 'Macro.laneFlow', 'Macro.cascade', 'Macro.reach',
  'Macro.curveDot', 'Macro.wires', 'Macro.endFlash', 'Macro.reverseMarks',
]);
// The Looper's loop, curve, record and demo (utils/looperMotion.js).
const LOOPER_FIELD_WORDS = Object.freeze({
  'Looper.demo': ['off', 'draw', 'shapes'],
});
const LOOPER_FIELD_SWITCHES = Object.freeze([
  'Looper.lapFlash', 'Looper.playheadTrail', 'Looper.playedLit', 'Looper.lapLamps', 'Looper.beadGlow', 'Looper.readout',
  'Looper.peakSpark', 'Looper.level', 'Looper.recGlow', 'Looper.penTrail', 'Looper.takeSwap',
]);
// The Matrix's routes, hand and demo (utils/matrixMotion.js).
const MATRIX_FIELD_WORDS = Object.freeze({
  'Matrix.demo': ['off', 'sweep', 'patch'],
});
const MATRIX_FIELD_SWITCHES = Object.freeze([
  'Matrix.routePulse', 'Matrix.cellGlow', 'Matrix.sourcePulse', 'Matrix.destinationSum', 'Matrix.valueThrown',
  'Matrix.activeHalo', 'Matrix.changeFlash',
]);
const JOYSTICK_FIELD_SWITCHES = Object.freeze([
  'Joystick.showTrail', 'Joystick.growHand', 'Joystick.touchRipple', 'Joystick.heldGlow', 'Joystick.stretch',
  'Joystick.settle', 'Joystick.litGrid', 'Joystick.gridRipple', 'Joystick.quadrantTint', 'Joystick.drawOn',
  'Joystick.cornerWeights', 'Joystick.nearestCorner', 'Joystick.blendReadout', 'Joystick.coordinates',
  'Joystick.rulers', 'Joystick.throwValues', 'Joystick.axisNames',
]);

const text = (value, max) => String(value ?? '').replace(/[\u0000-\u001f]/g, ' ').trim().slice(0, max);

/**
 * What a preset may set of each component's own settings (the Components showcase's), in the order the
 * components were added: a word its table knows, a number clamped to its range, a switch. These tables are
 * the preset's contract, what a file from someone else can set, and are narrower than what the inspector
 * offers (an LCD's animation may be made a Preset, never a File). cleanPreset tries each in turn, as it
 * used to in two or three lines of its own a component.
 */
const SECTION_FIELD_RULES = Object.freeze([
  // An LCD's motion, its graphic layer and its Screen effects.
  { words: LCD_FIELD_WORDS, ranges: LCD_FIELD_RANGES, switches: LCD_FIELD_SWITCHES },
  // A Keyboard's playing, its action and light, and the notes it shows.
  { words: KEYBOARD_FIELD_WORDS, ranges: KEYBOARD_FIELD_RANGES, switches: KEYBOARD_FIELD_SWITCHES },
  // A Pixel Display's layer, its Screen effects, its every-element settings and its test signal.
  { words: PIXEL_FIELD_WORDS, ranges: PIXEL_FIELD_RANGES, switches: PIXEL_FIELD_SWITCHES },
  // An Envelope's run, its playhead and stages, its shape changes and its edit aids.
  { words: ENVELOPE_FIELD_WORDS, ranges: ENVELOPE_FIELD_RANGES, switches: ENVELOPE_FIELD_SWITCHES },
  // An XY pad's puck, trail, field, corners and readouts, and its demo.
  { words: JOYSTICK_FIELD_WORDS, switches: JOYSTICK_FIELD_SWITCHES },
  // A Step Sequencer's playhead, steps, grid, words, edit aids and demo.
  { words: STEP_SEQUENCER_FIELD_WORDS, switches: STEP_SEQUENCER_FIELD_SWITCHES },
  // A wheel's (or a touch strip's) wheel, light, readout, trace and demo.
  { words: WHEEL_FIELD_WORDS, switches: WHEEL_FIELD_SWITCHES },
  // Drum Pads' strike, light, roll, words and demo.
  { words: DRUM_PAD_FIELD_WORDS, switches: DRUM_PAD_FIELD_SWITCHES },
  // A Crossfader's handle, blend, words and demo.
  { words: CROSSFADER_FIELD_WORDS, switches: CROSSFADER_FIELD_SWITCHES },
  // A Chord Pad's chord and words, an Arp's walk and words, and their demos.
  { words: CHORD_ARP_FIELD_WORDS, switches: CHORD_ARP_FIELD_SWITCHES },
  // A Note Ribbon's touch, notes, glide and demo.
  { words: NOTE_RIBBON_FIELD_WORDS, switches: NOTE_RIBBON_FIELD_SWITCHES },
  // A Transport's beat, position, tempo and demo.
  { words: TRANSPORT_FIELD_WORDS, switches: TRANSPORT_FIELD_SWITCHES },
  // A Matrix's routes, hand and demo.
  { words: MATRIX_FIELD_WORDS, switches: MATRIX_FIELD_SWITCHES },
  // A Looper's loop, curve, record and demo.
  { words: LOOPER_FIELD_WORDS, switches: LOOPER_FIELD_SWITCHES },
  // A Macro's knob, lanes, links and demo.
  { words: MACRO_FIELD_WORDS, switches: MACRO_FIELD_SWITCHES },
  // A Turing machine's step, chance, gate and demo.
  { words: TURING_FIELD_WORDS, switches: TURING_FIELD_SWITCHES },
  // A Recorder's playback, record, take and demo.
  { words: RECORDER_FIELD_WORDS, switches: RECORDER_FIELD_SWITCHES },
  // An Orbit's paths, output, links and demo.
  { words: ORBIT_FIELD_WORDS, switches: ORBIT_FIELD_SWITCHES },
  // A Kinetic's ball, walls, output and demo.
  { words: KINETIC_FIELD_WORDS, switches: KINETIC_FIELD_SWITCHES },
  // A Constellation's probe, stars, output and demo.
  { words: CONSTELLATION_FIELD_WORDS, switches: CONSTELLATION_FIELD_SWITCHES },
  // A Timbre's puck, anchors, output and demo.
  { words: TIMBRE_FIELD_WORDS, switches: TIMBRE_FIELD_SWITCHES },
  // A Router's input, curve, lanes and demo.
  { words: ROUTER_FIELD_WORDS, switches: ROUTER_FIELD_SWITCHES },
  // A Phrase's play, shape and demo.
  { words: PHRASE_FIELD_WORDS, switches: PHRASE_FIELD_SWITCHES },
  // A Setlist's change, ahead and demo.
  { words: SETLIST_FIELD_WORDS, switches: SETLIST_FIELD_SWITCHES },
  // A Harmoniser's chord, keys and demo.
  { words: HARMONISER_FIELD_WORDS, switches: HARMONISER_FIELD_SWITCHES },
  // A Split Zone's route, zones and demo.
  { words: SPLIT_ZONE_FIELD_WORDS, switches: SPLIT_ZONE_FIELD_SWITCHES },
  // A Constraint's rule, bars and demo.
  { words: CONSTRAINT_FIELD_WORDS, switches: CONSTRAINT_FIELD_SWITCHES },
  // A Numpad's keys, display and demo.
  { words: NUMPAD_FIELD_WORDS, switches: NUMPAD_FIELD_SWITCHES },
  // A Panic's alarm, fire and demo.
  { words: PANIC_FIELD_WORDS, switches: PANIC_FIELD_SWITCHES },
  // A Label's ink and demo.
  { words: LABEL_FIELD_WORDS, switches: LABEL_FIELD_SWITCHES },
  // A Group's or a Container's frame, inside and demo.
  { words: FRAME_FIELD_WORDS, switches: FRAME_FIELD_SWITCHES },
  // An Image's picture, light and demo.
  { words: IMAGE_FIELD_WORDS, switches: IMAGE_FIELD_SWITCHES },
  // A Scroll area's content, bar and demo.
  { words: SCROLL_FIELD_WORDS, switches: SCROLL_FIELD_SWITCHES },
  // A Tab container's strip, page and demo.
  { words: TAB_FIELD_WORDS, switches: TAB_FIELD_SWITCHES },
  // A Menu Bar's titles and demo.
  { words: MENU_BAR_FIELD_WORDS, switches: MENU_BAR_FIELD_SWITCHES },
  // A Curve Display's curve, dot, filter, equaliser, waveform and demo.
  { words: CURVE_FIELD_WORDS, ranges: CURVE_FIELD_RANGES, switches: CURVE_FIELD_SWITCHES },
  // A Shape's line, body and demo.
  { words: SHAPE_FIELD_WORDS, switches: SHAPE_FIELD_SWITCHES },
  // A Progress bar's fill, done and demo.
  { words: PROGRESS_FIELD_WORDS, switches: PROGRESS_FIELD_SWITCHES },
  // A Number's or a Range's step and demo.
  { words: SPINNER_FIELD_WORDS, switches: SPINNER_FIELD_SWITCHES },
  // A Text input's focus, typing and demo.
  { words: TEXT_INPUT_FIELD_WORDS, switches: TEXT_INPUT_FIELD_SWITCHES },
  // A Listbox's hover, selection, rows and demo.
  { words: LISTBOX_FIELD_WORDS, switches: LISTBOX_FIELD_SWITCHES },
  // A Combobox's open, place and demo.
  { words: COMBOBOX_FIELD_WORDS, switches: COMBOBOX_FIELD_SWITCHES },
]);

/** The value a preset keeps of a component's own setting, by SECTION_FIELD_RULES, or undefined. */
function keptSetting(path, value) {
  for (const { words, ranges, switches } of SECTION_FIELD_RULES) {
    if (words?.[path]?.includes(value)) return value;
    if (ranges?.[path] && Number.isFinite(Number(value))) return Math.min(ranges[path][1], Math.max(ranges[path][0], Number(value)));
    if (switches?.includes(path) && typeof value === 'boolean') return value;
  }
  return undefined;
}

/**
 * A preset read as data from anywhere — a file, a panel, the library — checked and tidied, or null.
 * What it keeps of an animation is what the editor writes; a kind it does not know is refused, so a
 * newer CEditor's preset says so rather than half-applying.
 */
export function cleanPreset(raw) {
  if (!raw || typeof raw !== 'object' || raw.format !== PRESET_FORMAT) return null;
  if (!(Number(raw.version) >= 1)) return null;
  const id = text(raw.id, 64);
  if (!/^[A-Za-z0-9_:-]+$/.test(id)) return null;
  const animations = {};
  for (const [key, node] of Object.entries(raw.animations ?? {}).slice(0, LIMITS.animations)) {
    const name = cleanPresetAnimationName(key);
    if (!name || !node || typeof node !== 'object') continue;
    if (!PRESET_KINDS.includes(String(node.kind ?? 'transition'))) return null;
    const { [LINK_KEY]: _link, ...rest } = deepCopy(node);
    animations[name] = { ...rest, _type: 'Animation', name };
  }
  const states = {};
  for (const [key, state] of Object.entries(raw.states ?? {})) {
    if (!/^[A-Za-z][A-Za-z0-9_ -]{0,39}$/.test(key) || !state || typeof state !== 'object') continue;
    // A state with a rule over the value (`valueNormalized > 0.9`) keeps it: without it, Overload
    // would hold all the time.
    const rule = typeof state.rule === 'string' ? state.rule.replace(/[\u0000-\u001f]/g, ' ').trim().slice(0, LIMITS.rule) : '';
    states[key] = {
      when: state.when && typeof state.when === 'object' ? deepCopy(state.when) : {},
      ...(rule ? { rule } : {}),
      patches: {
        component: state.patches?.component && typeof state.patches.component === 'object' ? deepCopy(state.patches.component) : {},
        parts: state.patches?.parts && typeof state.patches.parts === 'object' ? deepCopy(state.patches.parts) : {},
        // A choice group's options, all alike (choiceGroupStyle.js): an option grown under the
        // pointer, the others dimmed. Only the shared layer: a preset cannot name another group's rows.
        ...(state.patches?.segments?.shared && typeof state.patches.segments.shared === 'object'
          ? { segments: { shared: deepCopy(state.patches.segments.shared) } } : {}),
      },
    };
  }
  const fields = {};
  for (const [path, value] of Object.entries(raw.fields ?? {})) {
    // Only what a recipe is known to need: what a Label shows, set to a word; a knob's readout shown;
    // a part's resting opacity (a readout hidden until a state shows it); where the readout sits, at
    // the pointer's tip or in the cap (a stepped knob's choice, an odometer); a fader cap's lift.
    if (path === 'Text.shows' && /^[a-zA-Z]{1,24}$/.test(String(value))) fields[path] = String(value);
    else if (path === 'Behavior.showHandleLabels' && typeof value === 'boolean') fields[path] = value;
    else if (/^Parts\.[A-Za-z][A-Za-z0-9_]{0,39}\.opacity$/.test(path) && Number.isFinite(Number(value))) fields[path] = Math.min(1, Math.max(0, Number(value)));
    else if (path === 'Parts.labelCurrent.anchor' && ['tip', 'centre'].includes(value)) fields[path] = value;
    // A fader cap that can be lifted (the Slider's Lift and Grip): its lift at rest, 1.
    else if (/^Parts\.pointer(Current|Start|End)\.Layout\.lift$/.test(path) && Number.isFinite(Number(value))) fields[path] = Math.min(2, Math.max(0.5, Number(value)));
    // A meter's clip lamp, which no set draws, turned on to play on (the Meter, phase 2).
    else if (path === 'Parts.lamp.visible' && typeof value === 'boolean') fields[path] = value;
    // A meter's marker made its peak lamp: lit by the held peak rather than the reading.
    else if (path === 'Parts.marker.source' && ['reading', 'peak'].includes(value)) fields[path] = value;
    // A meter's scale's numbers, which no set turns on, turned on to play on.
    else if (path === 'Parts.scale.numerals' && typeof value === 'boolean') fields[path] = value;
    // A meter's needle: its ballistics (utils/meterMotion.js), and the peak it holds.
    else if (METER_FIELD_RANGES[path] && Number.isFinite(Number(value))) fields[path] = Math.min(METER_FIELD_RANGES[path][1], Math.max(METER_FIELD_RANGES[path][0], Number(value)));
    else if (path === 'Meter.peakHold' && typeof value === 'boolean') fields[path] = value;
    // Each component's own settings: an LCD's, a Keyboard's, a Pixel Display's and the rest (SECTION_FIELD_RULES).
    else {
      const kept = keptSetting(path, value);
      if (kept !== undefined) fields[path] = kept;
    }
  }
  // Settings alone are a preset too (a needle's ballistics); nothing at all is not.
  if (!Object.keys(animations).length && !Object.keys(fields).length) return null;
  return {
    format: PRESET_FORMAT,
    version: PRESET_FORMAT_VERSION,
    id,
    name: text(raw.name, LIMITS.name) || 'Animation preset',
    category: text(raw.category, LIMITS.category),
    tags: (Array.isArray(raw.tags) ? raw.tags : []).map((tag) => text(tag, LIMITS.tag)).filter(Boolean).slice(0, LIMITS.tags),
    size: Object.keys(animations).length > 1 ? 'recipe' : Object.keys(animations).length ? 'effect' : 'settings',
    colours: PRESET_COLOURS.includes(raw.colours) ? raw.colours : 'keep',
    revision: Math.max(1, Math.round(Number(raw.revision) || 1)),
    animations,
    states,
    fields,
  };
}

// --- As a file ----------------------------------------------------------------------------------

/** A preset as the text of a .ceanim file. */
export function presetFileText(preset) {
  return `${JSON.stringify(cleanPreset(preset), null, 2)}\n`;
}

/** A .ceanim file's text, read: `{ preset }` or `{ error }` saying what is wrong with it. */
export function readPresetFile(textValue) {
  const source = String(textValue ?? '');
  if (source.length > LIMITS.bytes) return { error: 'This file is too large to be an animation preset.' };
  let raw;
  try { raw = JSON.parse(source); } catch { return { error: 'This file is not an animation preset: it is not JSON.' }; }
  if (raw?.format !== PRESET_FORMAT) return { error: 'This file is not an animation preset.' };
  if (Number(raw.version) > PRESET_FORMAT_VERSION) return { error: `This animation preset was saved by a newer ${PRODUCT_NAME}.` };
  const preset = cleanPreset(raw);
  if (!preset) return { error: `This animation preset has nothing in it this ${PRODUCT_NAME} can play.` };
  return { preset };
}

/** A file name for a preset: its name, with what a file system refuses taken out. */
export function presetFileName(preset) {
  const base = String(preset?.name ?? 'Animation preset').replace(/[\\/:*?"<>|\u0000-\u001f]+/g, ' ').replace(/\s+/g, ' ').trim() || 'Animation preset';
  return `${base}${PRESET_FILE_EXTENSION}`;
}
