// componentCoverage.test.js — how much of each component the script surface actually describes.
//
// The Drum Pads shipped for a long time with verbs for eight of their twenty-three fields. Nothing
// said so. Every test passed, every verb worked, and the fifteen that were missing — including the
// choke groups, which are what makes a drum grid a drum grid — were invisible because a gap has no
// symptom. You cannot fail a test for a verb nobody wrote.
//
// So this is the test for the gap itself. It compares every family's verbs against the model
// section they write, and holds the difference to a stated rule rather than to a number:
//
//   STYLING is out.       Colours, palettes, tints. componentVerbs.js draws that line at the top of
//                         the file and no family crosses it. set() still addresses them.
//   GEOMETRY is out.      Padding, spacing, radii, tick widths — the pixel-level layout you nudge
//                         once in the inspector and never touch while playing.
//   EVERYTHING ELSE IS IN, or is named below with a reason. The list of exemptions is itself
//                         asserted, so a name left there after its field went away cannot quietly
//                         excuse the next real gap.
//
// The point is not the numbers. It is that adding a field to a component now forces a decision:
// give it a verb, or write down here why it does not get one.

import test from 'node:test';
import assert from 'node:assert/strict';

import { COMPONENT_FAMILIES } from '../src/CE_Application/scripting/componentVerbs.js';
import { SECTION_DEFAULTS } from '../src/CE_Application/models/sectionDefaults.js';

/** Styling: what a thing looks like, not what it does. */
const isStyling = (field) => /colour$|color$|^palette$|tint$|Bg$/i.test(field);

/** Geometry: the pixel-level layout of a control's own furniture. */
const GEOMETRY = new Set([
  'segmentGap', 'thickness', 'rounded', 'tickCount', 'majorTickCount', 'minorTickCount',
  'handleSize', 'indicatorSize', 'puckRadius', 'nodeRadius', 'dotRadius', 'lineWidth', 'trailLength',
  'padRadius', 'trackSize', 'stripSize', 'rowHeight', 'trackHeaderWidth', 'gap', 'scrollbarSize',
  'itemPadding', 'titleRadius', 'menuWidth', 'fontSize',
  'rowHeaderW', 'colHeaderH', 'charSpacing', 'lineSpacing', 'padding', 'fontScale',
  'dotMatrix', 'dotShape', 'dotPitch', 'snapGrid', 'gridDiv', 'gridX', 'gridY',
  'scrollGap', 'segments', 'arcStart', 'arcSweep',
]);

/**
 * Fields with no verb and a reason. Each entry is a promise that the omission was decided rather
 * than missed — and the reason is checked by a human reading it, which is the only check there is.
 */
const EXEMPT = {
  'drumpads.padAppearance': 'authoring: the pad face design, editable in Pad design and by set()',
  'drumpads.padForm': 'authoring: outline and matching hit area, editable in Pad design and by set()',
  'drumpads.padLayout': 'authoring: spatial arrangement, editable in Pad design and by set()',
  'crossfader.handleStyle': 'authoring: the cap shape, editable in Handle design and by set()',
  'macro.knobDesign': 'authoring: which knob the Macro draws (its own, or its set\'s), editable in Appearance and by set()',
  // Authoring surfaces: what the inspector is FOR. A script that rewrote a display's page layout
  // mid-song is not a performance, it is a different panel.
  'lcd.fields': 'a display layout is an authoring surface, not a performance one',
  'lcd.pages': 'ditto',
  // …and pixel.elements is NOT here any more: the scene is reachable by element name (the `elem`
  // verb kind). Nor are the layouts, on either display: layout() shows one, and on the LCD text()
  // and clear() write a layout's own text (lcdPositions.js). The zones and the switching rules are
  // still what the inspector is for.
  'pixel.pages': 'the switching rules are an authoring surface; layout() shows a layout as a soft key does',
  'pixel.customFont': 'a font file, chosen once',
  'pixel.splashFont': 'a font file, chosen once',
  // Text-entry plumbing: what an edit is ALLOWED to be, which the inspector decides once. The
  // buffer itself is no longer here — `editText` gained a verb (proposal 3), and the two entries
  // that used to excuse it were found by the assertion below rather than by anybody remembering.
  'lcd.editCharset': 'which characters an edit may use — an authoring choice, not a performance one',
  'lcd.editMaxLength': 'ditto',
  'lcd.activeScope': 'ditto',
  'pixel.editCharset': 'ditto',
  'pixel.editMaxLength': 'ditto',
  'pixel.activeScope': 'ditto',
  // Asset paths. ce.image addresses images; a second spelling here would be a worse one.
  'lcd.imageSrc': 'ce.image is how a script addresses an image',
  'lcd.animSrc': 'ditto',
  'lcd.imageDither': 'ditto',
  'lcd.animFrames': 'ditto',
  'pixel.imageSrc': 'ditto',
  'pixel.animSrc': 'ditto',
  'pixel.imageDither': 'ditto',
  'pixel.animFrames': 'ditto',
  'pixel.animSpriteCols': 'ditto',
  // Hardware description: what KIND of display this is. Changing it mid-set is not a gesture.
  'lcd.panelType': 'what kind of display this is — a build-time choice',
  'lcd.segmentType': 'ditto',
  'lcd.pixelWidth': 'ditto',
  'lcd.pixelHeight': 'ditto',
  'lcd.rows': 'ditto',
  'lcd.cols': 'ditto',
  'pixel.pixelsW': 'ditto',
  'pixel.pixelsH': 'ditto',
  // Collections whose shape belongs to the component's own editor.
  'timbre.targets': 'the morph targets a Timbre pad blends between — an authoring choice (open)',
  'constellation.targets': 'ditto (open)',
  'constellation.presets': 'ditto (open)',
  'matrix.rows': 'the matrix names its own axes from the panel (open)',
  'matrix.cols': 'ditto (open)',
  // How a meter's drawing gets to a level, and a level made up in Preview (utils/meterMotion.js): a
  // script gives a meter its level (meter.value), and the needle follows it as these say.
  // The LCD's Screen effects (utils/lcdEffects.js): how its screen behaves, set with its look, as a
  // meter's ballistics are; a script changes the words and the pages the effects play on.
  'lcd.powerOn': 'how the screen comes on as the panel opens, set with the display\'s look',
  'lcd.splashText': 'the boot splash\'s words, set with the display\'s look; a script writes the screen itself',
  'lcd.changeEffect': 'how a change of words plays in the cells, set with the display\'s look',
  'lcd.pageEffect': 'how a change of page plays, set with the display\'s look; a script changes the page',
  'lcd.idleDim': 'when the backlight dims for want of anything new, set with the display\'s look',
  'lcd.idleLevel': 'how far the backlight dims, set with the display\'s look',
  'lcd.messageFlash': 'whether the backlight flashes as an overlay comes up, set with the display\'s look',
  'meter.riseTime': 'how the drawing reaches a level, set with the meter\'s look; a script moves the level itself',
  'meter.fallTime': 'ditto',
  'meter.overshoot': 'ditto',
  'meter.testSignal': 'a stand-in for a signal in Preview only; a script gives a meter its level with meter.value',
  // The Pixel Display's Screen effects (utils/pixelEffects.js), as the LCD's: how its screen behaves,
  // set with its look; a script writes its elements and turns its pages, and the effects play on that.
  'pixel.powerOn': 'how the screen comes on as the panel opens, set with the display\'s look',
  'pixel.splashText': 'the boot splash\'s words, set with the display\'s look; a script writes the screen itself',
  'pixel.changeEffect': 'how a change of words plays in the dots, set with the display\'s look',
  'pixel.pageEffect': 'how a change of page plays, set with the display\'s look; a script changes the page with layout()',
  'pixel.elementEntry': 'how a page\'s elements arrive, set with the display\'s look',
  'pixel.idleDim': 'when the backlight dims for want of anything new, set with the display\'s look',
  'pixel.idleLevel': 'how far the backlight dims, set with the display\'s look',
  'pixel.messageFlash': 'whether the backlight flashes as an overlay comes up, set with the display\'s look',
  'pixel.afterglowMs': 'how its phosphor glows on, set with the display\'s look',
  'pixel.refreshRoll': 'ditto',
  'pixel.burnIn': 'ditto',
  // Every element at once: a script reaches each element by name (blink, show, text …), one at a time.
  'pixel.scrollAll': 'the whole screen\'s marquee, set with its look; a script reaches each element by name',
  'pixel.blinkAll': 'ditto; pixel.blink(name) blinks one',
  'pixel.smoothAll': 'ditto',
  'pixel.peakAll': 'ditto',
  'pixel.testSignal': 'a stand-in for a signal in Preview only; a script gives an element a source with pixel.source',
  // The Envelope's motion (utils/envelopeMotion.js): how it runs and draws itself, set with its look.
  // It runs on the notes the panel plays and MIDI in, drawn and never sent; a script moves its
  // playhead with envelope.phase and its points with pointX/pointY, and hears its stages with onStage.
  'envelope.playOn': 'whether it runs itself on the panel\'s notes, set with its look; a script moves the playhead with envelope.phase',
  'envelope.demo': 'notes of its own in Preview only; a script moves the playhead with envelope.phase',
  'envelope.holdMode': 'how it runs while a note is held, set with its look',
  'envelope.legato': 'ditto',
  'envelope.trace': 'how its playhead is drawn as it runs, set with its look',
  'envelope.levelLines': 'ditto',
  'envelope.sweepFill': 'ditto',
  'envelope.lightStage': 'how the stage it is in is shown, set with its look; a script hears the stages with onStage',
  'envelope.pointPulse': 'ditto',
  'envelope.sustainBreath': 'ditto',
  'envelope.stageNames': 'ditto',
  'envelope.morphMs': 'how a new shape is drawn, set with its look; a script gives it the shape with pointX/pointY',
  'envelope.ghost': 'ditto',
  'envelope.drawOn': 'how it opens with the panel, set with its look',
  'envelope.pointsIn': 'ditto',
  'envelope.growHand': 'what it draws under the hand as it is edited, set with its look',
  'envelope.dragReadout': 'ditto',
  'envelope.dragGuides': 'ditto',
  // The XY pad's motion (utils/joystickMotion.js): how it draws its puck, trail, field, corners and
  // readouts, set with its look; drawn and never sent. A script moves the puck with joystick.move,
  // and the drawing follows.
  'joystick.growHand': 'how its puck is drawn under the hand, set with its look; a script moves it with joystick.move',
  'joystick.touchRipple': 'ditto',
  'joystick.heldGlow': 'ditto',
  'joystick.stretch': 'ditto',
  'joystick.settle': 'ditto',
  'joystick.trailStyle': 'how its trail is drawn, set with its look',
  'joystick.litGrid': 'how its pad is drawn as the puck moves, set with its look',
  'joystick.gridRipple': 'ditto',
  'joystick.quadrantTint': 'ditto',
  'joystick.drawOn': 'how it opens with the panel, set with its look',
  'joystick.cornerWeights': 'how its corners show the blend they send, set with its look',
  'joystick.nearestCorner': 'ditto',
  'joystick.blendReadout': 'ditto',
  'joystick.coordinates': 'how its values are shown, set with its look',
  'joystick.rulers': 'ditto',
  'joystick.throwValues': 'ditto',
  'joystick.axisNames': 'ditto',
  'joystick.xName': 'the names those readouts use, set with its look',
  'joystick.yName': 'ditto',
  'joystick.demo': 'a stand-in for a hand in Preview only, drawn and never sent; a script moves the puck with joystick.move',
  // The pitch and mod wheels' motion (utils/wheelMotion.js): how the wheel draws, never a value.
  'ribbon.rollRidges': 'how the wheel is drawn as it moves, set with its look',
  'ribbon.settle': 'ditto',
  'ribbon.lift': 'ditto',
  'ribbon.detentTick': 'ditto',
  'ribbon.bendLight': 'how its value is lit beside it, set with its look',
  'ribbon.fillRail': 'ditto',
  'ribbon.centreLamp': 'ditto',
  'ribbon.ledLadder': 'ditto',
  'ribbon.readoutUnit': 'the words its readout uses, set with its look',
  'ribbon.bendRange': 'ditto: the semitones the readout and the ticks count, not what the synth bends',
  'ribbon.throwValues': 'ditto',
  'ribbon.bendArc': 'how where it is is traced beside it, set with its look',
  'ribbon.echo': 'ditto',
  'ribbon.ticks': 'ditto',
  'ribbon.touchRings': 'how a finger on the strip is drawn, set with its look',
  'ribbon.fingerTrail': 'ditto',
  'ribbon.touchGlow': 'ditto',
  'ribbon.demo': 'a stand-in for a hand in Preview only, drawn and never sent; a script moves the wheel with its value verb',
  // The Drum Pads' motion (utils/drumPadMotion.js): how a strike is drawn, never a note.
  'drumpads.flash': 'how a struck pad is drawn, set with its look',
  'drumpads.ripple': 'ditto',
  'drumpads.press': 'ditto',
  'drumpads.splash': 'ditto',
  'drumpads.velocityLight': 'how a pad is lit by how hard, how lately and how often it was struck, set with its look',
  'drumpads.afterglow': 'ditto',
  'drumpads.heat': 'ditto',
  'drumpads.chokeSnuff': 'ditto',
  'drumpads.rollStrobe': 'how a roll\'s restrikes and a flam\'s grace note are drawn, set with its look',
  'drumpads.flamFlash': 'ditto',
  'drumpads.nameThrown': 'the words thrown up as a pad is struck, set with its look',
  'drumpads.velocityThrown': 'ditto',
  'drumpads.headerTicker': 'ditto',
  'drumpads.demo': 'a stand-in for a hand in Preview only, drawn and never sent; nothing a script plays',
  // The Crossfader's motion (utils/crossfaderMotion.js): how the handle and the blend draw, never a value.
  'crossfader.lift': 'how the handle is drawn under the hand and at rest, set with its look',
  'crossfader.detentSnap': 'ditto',
  'crossfader.settle': 'ditto',
  'crossfader.scratchTrail': 'ditto',
  'crossfader.sideGlow': 'how the blend is lit, set with its look',
  'crossfader.blendWash': 'ditto',
  'crossfader.cutFlash': 'ditto',
  'crossfader.readout': 'the words its readout uses, set with its look',
  'crossfader.sideThrown': 'ditto',
  'crossfader.demo': 'a stand-in for a hand in Preview only, drawn and never sent; a script moves the handle with its mix verb',
  // The Chord Pad's and the Arp's motion (utils/chordArpMotion.js): how a chord and a step draw, never a note.
  'chordpad.bloom': 'how a chord taken is drawn, set with its look',
  'chordpad.strumLight': 'ditto',
  'chordpad.needle': 'ditto',
  'chordpad.voiceLines': 'ditto',
  'chordpad.chordThrown': 'the words thrown up as a chord is taken, set with its look',
  'chordpad.romanThrown': 'ditto',
  'chordpad.demo': 'a stand-in for a hand in Preview only, drawn and never sent; nothing a script plays',
  'arp.glide': 'how a step walked is drawn, set with its look',
  'arp.comet': 'ditto',
  'arp.stepPop': 'ditto',
  'arp.gateLight': 'ditto',
  'arp.noteThrown': 'the words thrown up as a step is walked, set with its look',
  'arp.demo': 'a stand-in for a Run in Preview only, drawn and never sent; a script runs it with its run verb',
  // The Note Ribbon's motion (utils/noteRibbonMotion.js): how the touch and its notes draw, never a note.
  'noteribbon.zoneGlow': 'how the touch is drawn, set with its look',
  'noteribbon.trail': 'ditto',
  'noteribbon.ripple': 'ditto',
  'noteribbon.lift': 'ditto',
  'noteribbon.noteThrown': 'how the notes played are shown, set with its look',
  'noteribbon.scaleDegrees': 'ditto',
  'noteribbon.interval': 'ditto',
  'noteribbon.afterglow': 'ditto',
  'noteribbon.pitchBubble': 'ditto',
  'noteribbon.snapPull': 'ditto',
  'noteribbon.demo': 'a stand-in for a hand in Preview only, drawn and never sent; nothing a script plays',
  // The Transport's motion (utils/transportMotion.js): how the clock is drawn, never the clock.
  'transport.beatFlash': 'how the beat is drawn, set with its look',
  'transport.beatLamps': 'ditto',
  'transport.pendulum': 'ditto',
  'transport.downbeatRing': 'ditto',
  'transport.barOdometer': 'how the position is drawn, set with its look',
  'transport.barProgress': 'ditto',
  'transport.loopSweep': 'ditto',
  'transport.countInThrown': 'ditto',
  'transport.tempoPulse': 'how the tempo is drawn, set with its look',
  'transport.swingLean': 'ditto',
  'transport.demo': 'a clock drawn in Preview only, never the real one; a script runs the real clock with ce.transport',
  // The Matrix's motion (utils/matrixMotion.js): how the routes are drawn, never an amount.
  'matrix.routePulse': 'how the routes are drawn, set with its look',
  'matrix.cellGlow': 'ditto',
  'matrix.sourcePulse': 'ditto',
  'matrix.destinationSum': 'ditto',
  'matrix.valueThrown': 'how a cell under the hand is drawn, set with its look',
  'matrix.activeHalo': 'ditto',
  'matrix.changeFlash': 'ditto',
  'matrix.demo': 'amounts drawn in Preview only, never sent; a script sets the real ones with ce.components.matrix',
  // The Looper's motion (utils/looperMotion.js): how the loop and its takes are drawn, never a take.
  'looper.lapFlash': 'how the loop is drawn, set with its look',
  'looper.playheadTrail': 'ditto',
  'looper.playedLit': 'ditto',
  'looper.lapLamps': 'ditto',
  'looper.beadGlow': 'how a take is drawn as it plays, set with its look',
  'looper.readout': 'ditto',
  'looper.peakSpark': 'ditto',
  'looper.level': 'ditto',
  'looper.recGlow': 'how a take is drawn as it is recorded, set with its look',
  'looper.penTrail': 'ditto',
  'looper.takeSwap': 'ditto',
  'looper.demo': 'takes drawn in Preview only, never stored or sent; a script records real ones with ce.components.looper',
  // The Macro's motion (utils/macroMotion.js): how the knob and its lanes are drawn, never the value.
  'macro.ringGlow': 'how the turn is drawn, set with its look',
  'macro.ringTicks': 'ditto',
  'macro.turnTrail': 'ditto',
  'macro.valueThrown': 'ditto',
  'macro.laneFlow': 'how the lanes are drawn, set with their look',
  'macro.cascade': 'ditto',
  'macro.reach': 'ditto',
  'macro.curveDot': 'ditto',
  'macro.wires': 'ditto',
  'macro.endFlash': 'ditto',
  'macro.reverseMarks': 'ditto',
  'macro.demo': 'a turn drawn in Preview only, never sent; a script turns the real knob with ce.components.macro',
  // The Turing machine's motion (utils/turingMotion.js): how its steps are drawn, never the register.
  'turing.headGlow': 'how the head is drawn, set with its look',
  'turing.stepFlash': 'ditto',
  'turing.headTrail': 'ditto',
  'turing.valueThrown': 'ditto',
  'turing.changeFlash': 'how chance is drawn, set with its look',
  'turing.changeGhost': 'ditto',
  'turing.lockMeter': 'ditto',
  'turing.loopSeam': 'ditto',
  'turing.gateFlash': 'how the gate is drawn, set with its look',
  'turing.thresholdLine': 'ditto',
  'turing.gateRing': 'ditto',
  'turing.demo': 'a register drawn in Preview only, never sent; a script sets the real one with ce.components.turing',
  // The Orbit's motion (utils/orbitMotion.js): how it is drawn going round, never what it sends.
  'orbit.pathArc': 'how the paths are drawn, set with its look',
  'orbit.lapFlash': 'ditto',
  'orbit.hubPulse': 'ditto',
  'orbit.edgeTicks': 'ditto',
  'orbit.meters': 'how the outputs are drawn, set with its look',
  'orbit.peakSpark': 'ditto',
  'orbit.shadow': 'ditto',
  'orbit.scope': 'ditto',
  'orbit.links': 'how the satellites are drawn together, set with its look',
  'orbit.lineUp': 'ditto',
  'orbit.demo': 'an orbit drawn in Preview only, never sent; a script moves the real one with ce.components.orbit',
  // The Kinetic's motion (utils/kineticMotion.js): how the ball is drawn, never what it sends.
  'kinetic.squash': 'how the ball is drawn, set with its look',
  'kinetic.speedGlow': 'ditto',
  'kinetic.ghosts': 'ditto',
  'kinetic.velocityArrow': 'ditto',
  'kinetic.wallFlash': 'how the walls are drawn, set with their look',
  'kinetic.impactRing': 'ditto',
  'kinetic.bounceCount': 'ditto',
  'kinetic.crosshair': 'how the outputs are drawn, set with its look',
  'kinetic.speedMeter': 'ditto',
  'kinetic.gateLamp': 'ditto',
  'kinetic.demo': 'a ball drawn in Preview only, never sent; a script flings the real one with ce.components.kinetic',
  // The Constellation's motion (utils/constellationMotion.js): how the map is drawn, never what it sends.
  'constellation.probeTrail': 'how the probe is drawn, set with its look',
  'constellation.probeRipple': 'ditto',
  'constellation.blendLines': 'ditto',
  'constellation.recallFlash': 'ditto',
  'constellation.twinkle': 'how the stars are drawn, set with their look',
  'constellation.weightHalo': 'ditto',
  'constellation.nameThrown': 'ditto',
  'constellation.targetBars': 'how the outputs are drawn, set with its look',
  'constellation.linkPulse': 'ditto',
  'constellation.demo': 'a probe drawn in Preview only, never sent; a script moves the real one with ce.components.constellation',
  // The Timbre's motion (utils/timbreMotion.js): how the pad is drawn, never what it sends.
  'timbre.puckTrail': 'how the puck is drawn, set with its look',
  'timbre.puckRipple': 'ditto',
  'timbre.puckTint': 'ditto',
  'timbre.crosshair': 'ditto',
  'timbre.weightLines': 'how the anchors are drawn, set with their look',
  'timbre.anchorSwell': 'ditto',
  'timbre.nameThrown': 'ditto',
  'timbre.targetBars': 'how the outputs are drawn, set with its look',
  'timbre.blendRing': 'ditto',
  'timbre.demo': 'a puck drawn in Preview only, never sent; a script moves the real one with ce.components.timbre',
  // The Router's motion (utils/routerMotion.js): how the router is drawn, never what it sends.
  'router.inputHistory': 'how the input is drawn, set with its look',
  'router.sourceLamp': 'ditto',
  'router.inputValue': 'ditto',
  'router.curveTrace': 'how the curve is drawn, set with its look',
  'router.curveGlow': 'ditto',
  'router.nodeFlash': 'ditto',
  'router.laneWires': 'how the lanes are drawn, set with their look',
  'router.peakHold': 'ditto',
  'router.laneGlow': 'ditto',
  'router.demo': 'an input drawn in Preview only, never sent; a real controller or a linked control moves the real one',
  // The Constraint's motion (utils/constraintMotion.js): how the cell is drawn, never what it sends.
  'constraint.pushArrows': 'how the rule is drawn, set with its look',
  'constraint.sumStack': 'ditto',
  'constraint.chainPulse': 'ditto',
  'constraint.badgeFlash': 'ditto',
  'constraint.ghosts': 'how the bars are drawn, set with their look',
  'constraint.driverGlow': 'ditto',
  'constraint.deltas': 'ditto',
  'constraint.demo': 'bars drawn in Preview only, never sent; a script moves the real ones with ce.components.constraint',
  // The Panic's motion (utils/panicMotion.js): how the button is drawn, never what it sends.
  'panic.hazard': 'how the button is drawn waiting, set with its look',
  'panic.beacon': 'ditto',
  'panic.scopeTicks': 'ditto',
  'panic.shockwave': 'how the button is drawn firing, set with its look',
  'panic.channelSweep': 'ditto',
  'panic.sentTick': 'ditto',
  'panic.demo': 'a press drawn in Preview only, never sent; a script fires the real one with ce.components.panic',
  // The Menu Bar's rows are reached by ce.ui, by a row's id: a second way in here would be a worse one.
  'menubar.rows': 'ce.ui.menuRow changes a row and ce.ui.menuOpen opens a title; the rows themselves are authored in the inspector',
  'menubar.accent': 'styling: the colour of the lit row and the tick, a colour by another name',
  'menubar.titleStyle': 'styling: how the lit title is drawn (filled, framed, underlined, a pill)',
  'menubar.bold': 'styling: the titles\' lettering',
  'menubar.fontFamily': 'ditto',
  'menubar.fontWeight': 'ditto',
  'stepsequencer.position': 'stored and read by nothing: the playhead is the preview\'s own, and starts at the first step',
  'stepsequencer.channel': 'only a fallback for a track that carries no channel, which none does; channel() sets a track\'s',
  'stepsequencer.cellForm': 'styling: the shape of a cell',
  'stepsequencer.beatEvery': 'styling: where the heavier grid lines fall',
  // How a Listbox is dressed: chosen once with its colours, and nothing a row pick depends on.
  'listbox.selectionStyle': 'styling: how the selected row is marked (bar, stripe, outline, tick, bold), editable in the inspector and by set()',
  'listbox.zebra': 'styling: alternate rows shaded',
  'listbox.cardRows': 'styling: rows drawn as separate cards',
  'listbox.fadeEdges': 'styling: the fade at the top and bottom',
  'listbox.scrollbar': 'styling: how the scrollbar is drawn',
  'listbox.hoverHighlight': 'styling: the shade under the pointer',
  'listbox.hoverAnim': 'styling: the animation of the row under the pointer',
  'listbox.selectionAnim': 'styling: the selection mark sliding between rows',
  'listbox.choiceSource': 'authoring: where the rows come from (the value list, the device\'s presets, the factory catalogue) decides what the list is',
  // The look of the tab strip, chosen with the colours beside it in the inspector.
  'tabcontainer.appearance': 'styling: how the tabs are drawn (flat, or as buttons), editable in the inspector and by set()',
  // The motion of the families that gained a module of their own with the Tab Container and its
  // neighbours (utils/motionSources.js): how each is drawn moving, set in the inspector with its look,
  // as a meter's ballistics are. A script changes what the motion plays on, not the motion.
  'tabcontainer.indicator': 'motion: how the Tab Container is drawn moving, set with its look',
  'tabcontainer.tabFlash': 'ditto',
  'tabcontainer.tabRipple': 'ditto',
  'tabcontainer.pageSlide': 'ditto',
  'tabcontainer.pageFade': 'ditto',
  'tabcontainer.nameThrown': 'ditto',
  'tabcontainer.pageDots': 'ditto',
  'tabcontainer.demo': 'a page change drawn in Preview only; a script turns the real page with ce.components.tabcontainer',
  'listbox.pickFlash': 'motion: how the Listbox is drawn moving, set with its look',
  'listbox.pickPulse': 'ditto',
  'listbox.cascade': 'ditto',
  'listbox.demo': 'a pick drawn in Preview only; a script selects the real row with ce.components.listbox',
  'stepsequencer.playheadStyle': 'motion: how the Step Sequencer is drawn moving, set with its look',
  'stepsequencer.glide': 'ditto',
  'stepsequencer.comet': 'ditto',
  'stepsequencer.trigger': 'ditto',
  'stepsequencer.rowLight': 'ditto',
  'stepsequencer.beatFlash': 'ditto',
  'stepsequencer.downbeat': 'ditto',
  'stepsequencer.cycleSweep': 'ditto',
  'stepsequencer.velocityHeight': 'ditto',
  'stepsequencer.stepCount': 'ditto',
  'stepsequencer.notesThrown': 'ditto',
  'stepsequencer.barBeat': 'ditto',
  'stepsequencer.stepPop': 'ditto',
  'stepsequencer.paintTrail': 'ditto',
  'stepsequencer.demo': 'a run drawn in Preview only, never sent; a script runs the real one with ce.components.stepsequencer',
  'keyboard.keyTravel': 'motion: how the Keyboard is drawn moving, set with its look',
  'keyboard.pressMs': 'ditto',
  'keyboard.releaseMs': 'ditto',
  'keyboard.spring': 'ditto',
  'keyboard.keyGlow': 'ditto',
  'keyboard.colourBy': 'ditto',
  'keyboard.afterglowMs': 'ditto',
  'keyboard.lightGuide': 'ditto',
  'keyboard.echo': 'ditto',
  'keyboard.echoChannel': 'ditto',
  'keyboard.demo': 'keys drawn pressed in Preview only, never sent',
  'numpad.pressFlash': 'motion: how the Numpad is drawn moving, set with its look',
  'numpad.keyRipple': 'ditto',
  'numpad.digitFlight': 'ditto',
  'numpad.cursor': 'ditto',
  'numpad.commitFlash': 'ditto',
  'numpad.valueRoll': 'ditto',
  'numpad.rangeBar': 'ditto',
  'numpad.demo': 'an entry drawn in Preview only, never committed',
  'scrollarea.glide': 'motion: how the Scroll Area is drawn moving, set with its look',
  'scrollarea.bounce': 'ditto',
  'scrollarea.edgeFade': 'ditto',
  'scrollarea.thumbGlow': 'ditto',
  'scrollarea.readout': 'ditto',
  'scrollarea.hint': 'ditto',
  'scrollarea.demo': 'a scroll drawn in Preview only; a script scrolls the real one with ce.components.scrollarea',
  'shape.drawOn': 'motion: how the Shape is drawn moving, set with its look',
  'shape.dashMarch': 'ditto',
  'shape.trace': 'ditto',
  'shape.spin': 'ditto',
  'shape.ripple': 'ditto',
  'shape.glow': 'ditto',
  'shape.demo': 'its motion played in Preview only',
  // The Curve Display's motion (utils/curveMotion.js): how the curve and its dots draw, never a value.
  'curvedisplay.drawOn': 'motion: how the Curve Display is drawn moving, set with its look',
  'curvedisplay.morphMs': 'ditto',
  'curvedisplay.ghost': 'ditto',
  'curvedisplay.lineGlow': 'ditto',
  'curvedisplay.growHand': 'ditto',
  'curvedisplay.touchRipple': 'ditto',
  'curvedisplay.dragGuides': 'ditto',
  'curvedisplay.dragReadout': 'ditto',
  'curvedisplay.peakGlow': 'ditto',
  'curvedisplay.cutoffLine': 'ditto',
  'curvedisplay.stopBand': 'ditto',
  'curvedisplay.bandLit': 'ditto',
  'curvedisplay.gainThrown': 'ditto',
  'curvedisplay.flatTick': 'ditto',
  'curvedisplay.waveScroll': 'ditto',
  'curvedisplay.scanDot': 'ditto',
  'curvedisplay.levelBreath': 'ditto',
  'curvedisplay.demo': 'a stand-in for a hand in Preview only, drawn and never sent; a script moves the curve with its own verbs',
  'menubar.indicator': 'motion: how the Menu Bar is drawn moving, set with its look',
  'menubar.titleFlash': 'ditto',
  'menubar.titleRipple': 'ditto',
  'menubar.demo': 'a title opening drawn in Preview only; a script opens the real one with ce.ui.menuOpen',
};

/** Every field of a family's section that no verb writes. */
function uncovered(fam) {
  const fields = Object.keys(SECTION_DEFAULTS[fam.section] ?? {}).filter((k) => !k.startsWith('_'));
  const written = new Set();
  for (const verb of fam.verbs) {
    for (const f of [verb.f, verb.fx, verb.fy]) if (f) written.add(f);
  }
  return fields.filter((f) => !written.has(f));
}

test('every component field has a verb, is styling, is geometry, or is exempt with a reason', () => {
  const undecided = [];
  for (const fam of COMPONENT_FAMILIES) {
    for (const field of uncovered(fam)) {
      if (isStyling(field) || GEOMETRY.has(field)) continue;
      if (EXEMPT[`${fam.id}.${field}`]) continue;
      undecided.push(`${fam.id}.${field}`);
    }
  }
  assert.deepEqual(undecided, [],
    'component fields a script cannot reach and nothing explains:\n  '
    + `${undecided.join('\n  ')}\n\nGive each one a verb, or add it to EXEMPT with a reason.`);
});

test('nothing is exempt or excluded from a field that no longer exists', () => {
  // The other half, and the one that rots. A name left in either list after its field went away
  // silently excuses the next real gap that happens to share it.
  const real = new Set();
  for (const fam of COMPONENT_FAMILIES) {
    for (const f of Object.keys(SECTION_DEFAULTS[fam.section] ?? {})) real.add(`${fam.id}.${f}`);
  }
  assert.deepEqual(Object.keys(EXEMPT).filter((k) => !real.has(k)), [],
    'EXEMPT names a field no component has');

  // The same rot from the other direction, and the one that actually happened: a field that GAINS
  // a verb leaves its excuse behind, and the excuse then reads as a standing decision not to give
  // it one. `pixel.elements` sat here saying "an authoring surface, not a performance one" for as
  // long as it took to build the verbs that disprove it.
  const covered = new Set();
  for (const fam of COMPONENT_FAMILIES) {
    for (const verb of fam.verbs) {
      for (const f of [verb.f, verb.fx, verb.fy]) if (f) covered.add(`${fam.id}.${f}`);
    }
  }
  assert.deepEqual(Object.keys(EXEMPT).filter((k) => covered.has(k)), [],
    'EXEMPT excuses a field that now has a verb — delete the entry');

  const anyField = new Set();
  for (const fam of COMPONENT_FAMILIES) {
    for (const f of Object.keys(SECTION_DEFAULTS[fam.section] ?? {})) anyField.add(f);
  }
  assert.deepEqual([...GEOMETRY].filter((f) => !anyField.has(f)), [],
    'GEOMETRY names a field no component has');
});

test('editable and the show flags are derived, not written out per family', () => {
  // Twenty-two sections carry `editable` with one meaning, and every optional thing a component
  // draws has a `showX`. They were missing from every family at once, which is the signature of a
  // rule rather than of twenty-two separate oversights — so they come from the model, and a
  // component added tomorrow gets them without anybody remembering.
  for (const fam of COMPONENT_FAMILIES) {
    const defaults = SECTION_DEFAULTS[fam.section] ?? {};
    const written = new Set(fam.verbs.map((verb) => verb.f).filter(Boolean));
    for (const field of Object.keys(defaults)) {
      if (typeof defaults[field] !== 'boolean') continue;
      if (field !== 'editable' && !/^show[A-Z]/.test(field)) continue;
      assert.ok(written.has(field), `${fam.id}.${field} has no verb — the derivation missed it`);
    }
  }
  // And they are BOOL toggles, so one footswitch does both jobs.
  const editable = COMPONENT_FAMILIES
    .filter((f) => 'editable' in (SECTION_DEFAULTS[f.section] ?? {}))
    .map((f) => f.verbs.find((verb) => verb.f === 'editable'));
  assert.ok(editable.length >= 20, 'editable should be nearly universal');
  for (const verb of editable) assert.equal(verb.k, 'bool');
  for (const verb of editable) assert.equal(verb.toggle, true);
});
