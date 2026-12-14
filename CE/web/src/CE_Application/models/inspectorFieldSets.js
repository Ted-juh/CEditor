// inspectorFieldSets.js — the inspector fields of the sections that are drawn from data.
//
// Each set is what the section's editor used to spell out by hand, field for field: the same label,
// span, hint, range, step, default and display. utils/inspectorFields.js describes the kinds and
// properties/FieldList.svelte draws them. `slot` entries are the editor's own snippets, kept in place.
//
// These are also the scripting API's ranges. componentVerbs.js reads each of these fields' min/max
// instead of repeating the numbers, so the inspector and a script cannot disagree about a field. It
// reads them from scriptFieldRanges.generated.js, which scripts/generate-runtime-tables.mjs writes
// from these sets (`npm run gen:runtime-tables` after changing a range), so that the exported player,
// which reaches componentVerbs.js, does not carry this file. `script: { min, max }` marks the few where a script deliberately
// reaches further than the inspector; test/inspectorFields.test.js holds that it is never narrower,
// and holds every select that names a `table` to exactly the values the component reads.

import { CROSSFADER_LAWS } from '../utils/crossfaderLayout.js';
import { XFADE_DEMOS, XFADE_DEMO_LABELS, XFADE_READOUTS, XFADE_READOUT_LABELS } from '../utils/crossfaderMotion.js';
import { CURVE_DEMOS, CURVE_DEMO_LABELS, MORPH_MAX_MS } from '../utils/curveMotion.js';
import { CHORD_DEMOS, CHORD_DEMO_LABELS, ARP_DEMOS, ARP_DEMO_LABELS } from '../utils/chordArpMotion.js';
import { RIBBON_DEMOS, RIBBON_DEMO_LABELS } from '../utils/noteRibbonMotion.js';
import { TRANSPORT_DEMOS, TRANSPORT_DEMO_LABELS } from '../utils/transportMotion.js';
import { MATRIX_DEMOS, MATRIX_DEMO_LABELS } from '../utils/matrixMotion.js';
import { LOOPER_DEMOS, LOOPER_DEMO_LABELS } from '../utils/looperMotion.js';
import { MACRO_DEMOS, MACRO_DEMO_LABELS } from '../utils/macroMotion.js';
import { TURING_DEMOS, TURING_DEMO_LABELS } from '../utils/turingMotion.js';
import { RECORDER_DEMOS, RECORDER_DEMO_LABELS } from '../utils/recorderMotion.js';
import { ORBIT_DEMOS, ORBIT_DEMO_LABELS } from '../utils/orbitMotion.js';
import { KINETIC_DEMOS, KINETIC_DEMO_LABELS } from '../utils/kineticMotion.js';
import { CONSTELLATION_DEMOS, CONSTELLATION_DEMO_LABELS } from '../utils/constellationMotion.js';
import { TIMBRE_DEMOS, TIMBRE_DEMO_LABELS } from '../utils/timbreMotion.js';
import { ROUTER_DEMOS, ROUTER_DEMO_LABELS } from '../utils/routerMotion.js';
import { PHRASE_DEMOS, PHRASE_DEMO_LABELS } from '../utils/phraseMotion.js';
import { SETLIST_DEMOS, SETLIST_DEMO_LABELS } from '../utils/setlistMotion.js';
import { HARMONISER_DEMOS, HARMONISER_DEMO_LABELS } from '../utils/harmoniserMotion.js';
import { SPLIT_DEMOS, SPLIT_DEMO_LABELS } from '../utils/splitZoneMotion.js';
import { CONSTRAINT_DEMOS, CONSTRAINT_DEMO_LABELS } from '../utils/constraintMotion.js';
import { NUMPAD_DEMOS, NUMPAD_DEMO_LABELS } from '../utils/numpadMotion.js';
import { PANIC_DEMOS, PANIC_DEMO_LABELS } from '../utils/panicMotion.js';
import { LABEL_DEMOS, LABEL_DEMO_LABELS } from '../utils/labelMotion.js';
import { COMBOBOX_DEMOS, COMBOBOX_DEMO_LABELS } from '../utils/comboboxMotion.js';
import { LISTBOX_DEMOS, LISTBOX_DEMO_LABELS } from '../utils/listboxMotion.js';
import { TEXT_INPUT_DEMOS, TEXT_INPUT_DEMO_LABELS } from '../utils/textInputMotion.js';
import { SPINNER_DEMOS, SPINNER_DEMO_LABELS } from '../utils/spinnerMotion.js';
import { PROGRESS_DEMOS, PROGRESS_DEMO_LABELS } from '../utils/progressMotion.js';
import { SHAPE_DEMOS, SHAPE_DEMO_LABELS } from '../utils/shapeMotion.js';
import { TAB_DEMOS, TAB_DEMO_LABELS } from '../utils/tabMotion.js';
import { MENU_BAR_DEMOS, MENU_BAR_DEMO_LABELS } from '../utils/menuBarMotion.js';
import { SCROLL_DEMOS, SCROLL_DEMO_LABELS } from '../utils/scrollMotion.js';
import { IMAGE_DEMOS, IMAGE_DEMO_LABELS } from '../utils/imageMotion.js';
import { FRAME_DEMOS, FRAME_DEMO_LABELS } from '../utils/frameMotion.js';
import { JOYSTICK_DEMOS, JOYSTICK_DEMO_LABELS } from '../utils/joystickMotion.js';
import {
  ENVELOPE_PLAY_ON, ENVELOPE_PLAY_LABELS, ENVELOPE_HOLD_MODES, ENVELOPE_HOLD_LABELS, ENVELOPE_TRACES, ENVELOPE_TRACE_LABELS,
} from '../utils/envelopeMotion.js';
import { STEP_PLAYHEAD_STYLES, STEP_PLAYHEAD_LABELS, STEP_TRIGGERS, STEP_TRIGGER_LABELS } from '../utils/stepSequencerMotion.js';
import { DRUM_DEMOS, DRUM_DEMO_LABELS } from '../utils/drumPadMotion.js';

// The XY pad's motion (utils/joystickMotion.js), drawn in Preview and the player, never sent. The two
// names are the editor's own text fields, in place.
export const JOYSTICK_MOTION_FIELDS = [
  { key: 'growHand', kind: 'toggle', label: 'Grow', span: 1, defaultOn: false, hint: 'The puck grows under the hand.' },
  { key: 'touchRipple', kind: 'toggle', label: 'Ripple', span: 1, defaultOn: false, hint: 'A ring spreads from where the pad is touched.' },
  { key: 'heldGlow', kind: 'toggle', label: 'Glow', span: 1, defaultOn: false, hint: 'The puck glows while it is held.' },
  { key: 'stretch', kind: 'toggle', label: 'Stretch', span: 1, defaultOn: false, hint: 'The puck stretches along a fast move.' },
  { key: 'settle', kind: 'toggle', label: 'Settle', span: 1, defaultOn: false, hint: 'A small bounce as the puck comes to rest after the hand lets go.' },
  { key: 'litGrid', kind: 'toggle', label: 'Lit grid', span: 1, defaultOn: false, hint: 'Grid lines near the puck light up.' },
  { key: 'gridRipple', kind: 'toggle', label: 'Grid ripple', span: 1, defaultOn: false, hint: 'A ripple runs across the grid from a touch.' },
  { key: 'quadrantTint', kind: 'toggle', label: 'Quadrant', span: 1, defaultOn: false, hint: 'The quadrant the puck is in is tinted.' },
  { key: 'drawOn', kind: 'toggle', label: 'Draw on', span: 1, defaultOn: false, hint: 'The pad is drawn in as the panel opens: its frame, its grid, the crosshair, then the puck.' },
  { key: 'cornerWeights', kind: 'toggle', label: 'Weights', span: 1, defaultOn: false, hint: 'Each corner\'s mark and letter grow with its share of the blend the corners send.' },
  { key: 'nearestCorner', kind: 'toggle', label: 'Nearest', span: 1, defaultOn: false, hint: 'The corner the puck is nearest is lit, and its name thrown as it changes.' },
  { key: 'blendReadout', kind: 'toggle', label: 'Shares', span: 1, defaultOn: false, hint: 'Each corner\'s share of the blend, in per cent.' },
  { key: 'coordinates', kind: 'toggle', label: 'Coordinates', span: 1, defaultOn: false, hint: 'X and Y beside the puck, as the ports send them.' },
  { key: 'rulers', kind: 'toggle', label: 'Rulers', span: 1, defaultOn: false, hint: 'X and Y where the crosshair meets the edges.' },
  { key: 'throwValues', kind: 'toggle', label: 'Throw', span: 1, defaultOn: false, hint: 'X and Y thrown from the puck as the hand lets go.' },
  { key: 'axisNames', kind: 'toggle', label: 'Axis names', span: 1, defaultOn: false, hint: 'The axes named along the edges.' },
  { slot: 'xName' },
  { slot: 'yName' },
  { key: 'demo', kind: 'select', label: 'Demo', span: 2, default: 'off', table: JOYSTICK_DEMOS, hint: 'In Preview only: the puck moves by itself, drawn and never sent, until a hand takes it; back after a pause when the hand lets go. Never in an exported plug-in.',
    options: JOYSTICK_DEMOS.map((value) => [value, JOYSTICK_DEMO_LABELS[value]]) },
];

// The Envelope's motion (utils/envelopeMotion.js): its playhead run by notes, and what plays on the
// curve, in Preview and the player. Nothing is sent.
export const ENVELOPE_MOTION_FIELDS = [
  { key: 'playOn', kind: 'select', label: 'Play', span: 2, default: 'off', table: ENVELOPE_PLAY_ON, hint: 'On notes: the playhead runs itself through attack and decay as a note starts, waits at the sustain point while it is held, and releases as it ends, at the envelope\'s own times. It hears the panel\'s keyboards and MIDI in, and sends nothing.',
    options: ENVELOPE_PLAY_ON.map((value) => [value, ENVELOPE_PLAY_LABELS[value]]) },
  { key: 'holdMode', kind: 'select', label: 'Hold', span: 2, default: 'sustain', table: ENVELOPE_HOLD_MODES, hint: 'What a held note does at the sustain point: wait there, or loop the loop region (or from the first point to the sustain point).',
    options: ENVELOPE_HOLD_MODES.map((value) => [value, ENVELOPE_HOLD_LABELS[value]]) },
  { key: 'demo', kind: 'toggle', label: 'Demo', span: 1, defaultOn: false, hint: 'In Preview only: notes of its own, so the playhead runs with nothing plugged in. Never in an exported plug-in.' },
  { key: 'legato', kind: 'toggle', label: 'Legato', span: 1, defaultOn: false, hint: 'A note while another is held carries on rather than starting the envelope again.' },
  { key: 'trace', kind: 'select', label: 'Trace', span: 2, default: 'dot', table: ENVELOPE_TRACES, hint: 'How the playhead looks: a dot, a comet with a fading tail, or a glow.',
    options: ENVELOPE_TRACES.map((value) => [value, ENVELOPE_TRACE_LABELS[value]]) },
  { key: 'levelLines', kind: 'toggle', label: 'Level Lines', span: 1, defaultOn: false, hint: 'Guides from the playhead to both axes, its level beside them.' },
  { key: 'sweepFill', kind: 'toggle', label: 'Sweep Fill', span: 1, defaultOn: false, hint: 'The fill under the curve lit up to the playhead.' },
  { key: 'lightStage', kind: 'toggle', label: 'Light Stage', span: 1, defaultOn: false, hint: 'The segment playing lit.' },
  { key: 'pointPulse', kind: 'toggle', label: 'Point Pulse', span: 1, defaultOn: false, hint: 'A point pulses as the playhead passes it.' },
  { key: 'sustainBreath', kind: 'toggle', label: 'Sustain Breath', span: 1, defaultOn: false, hint: 'The sustain line breathes while a note is held there.' },
  { key: 'stageNames', kind: 'toggle', label: 'Stage Names', span: 1, defaultOn: false, hint: 'ATTACK, DECAY, SUSTAIN, RELEASE thrown from their point as each begins.' },
  { key: 'morphMs', kind: 'number', label: 'Morph', numberLabel: 'ms', span: 1, compact: true, integer: true, min: 0, max: 2000, step: 20, default: 0, hint: 'A new shape (a fader moved, a preset chosen) eased into over this long, in ms. 0 = at once.' },
  { key: 'ghost', kind: 'toggle', label: 'Ghost', span: 1, defaultOn: false, hint: 'The old shape left fading when the shape changes.' },
  { key: 'drawOn', kind: 'toggle', label: 'Draw On', span: 1, defaultOn: false, hint: 'The curve drawn on as the panel opens.' },
  { key: 'pointsIn', kind: 'toggle', label: 'Points In', span: 1, defaultOn: false, hint: 'The points pop in one after another as the panel opens.' },
  { key: 'growHand', kind: 'toggle', label: 'Grow', span: 1, defaultOn: false, hint: 'The point under the hand, and the one dragged, grow.' },
  { key: 'dragReadout', kind: 'toggle', label: 'Readout', span: 1, defaultOn: false, hint: 'The dragged point\'s time and level beside it.' },
  { key: 'dragGuides', kind: 'toggle', label: 'Guides', span: 1, defaultOn: false, hint: 'Guides from the dragged point to both axes.' },
];

// The Step Sequencer's motion (utils/stepSequencerMotion.js), in Preview and the player, never sent.
export const STEP_SEQUENCER_MOTION_FIELDS = [
  { key: 'playheadStyle', kind: 'select', label: 'Playhead', span: 2, default: 'column', table: STEP_PLAYHEAD_STYLES, hint: 'How the step it is on is shown.',
    options: STEP_PLAYHEAD_STYLES.map((value) => [value, STEP_PLAYHEAD_LABELS[value]]) },
  { key: 'glide', kind: 'toggle', label: 'Glide', span: 1, defaultOn: false, hint: 'The playhead slides to the next step instead of jumping.' },
  { key: 'comet', kind: 'toggle', label: 'Comet', span: 1, defaultOn: false, hint: 'The steps just played fade out behind the playhead.' },
  { key: 'trigger', kind: 'select', label: 'As a step plays', span: 2, default: 'none', table: STEP_TRIGGERS, hint: 'What its lit cells do as the step plays.',
    options: STEP_TRIGGERS.map((value) => [value, STEP_TRIGGER_LABELS[value]]) },
  { key: 'rowLight', kind: 'toggle', label: 'Row light', span: 2, defaultOn: false, hint: 'The name of each row that plays lights in its colour.' },
  { key: 'beatFlash', kind: 'toggle', label: 'Beat flash', span: 1, defaultOn: false, hint: 'The beat lines flash as the playhead reaches them.' },
  { key: 'downbeat', kind: 'toggle', label: 'Downbeat', span: 1, defaultOn: false, hint: 'Step one is marked, and glows as the pattern comes round.' },
  { key: 'cycleSweep', kind: 'toggle', label: 'Sweep', span: 1, defaultOn: false, hint: 'A wash sweeps across the grid as the pattern starts again.' },
  { key: 'velocityHeight', kind: 'toggle', label: 'Tall', span: 1, defaultOn: false, hint: 'Each lit cell is as tall as it is hard, rather than fainter. Square cells only.' },
  { key: 'stepCount', kind: 'toggle', label: 'Step', span: 1, defaultOn: false, hint: 'The step it is on, of how many, above the track names.' },
  { key: 'notesThrown', kind: 'toggle', label: 'Notes', span: 1, defaultOn: false, hint: 'The notes it plays thrown up from their cells.' },
  { key: 'barBeat', kind: 'toggle', label: 'Bar & beat', span: 1, defaultOn: false, hint: 'Bar, beat and step, as a DAW counts them, below the track names.' },
  { key: 'stepPop', kind: 'toggle', label: 'Step pop', span: 1, defaultOn: false, hint: 'A step pops as you switch it on, and shrinks away as you switch it off.' },
  { key: 'paintTrail', kind: 'toggle', label: 'Trail', span: 1, defaultOn: false, hint: 'The steps you paint across stay outlined a moment.' },
  { key: 'demo', kind: 'toggle', label: 'Demo', span: 1, defaultOn: false, hint: 'In Preview only: it walks its own pattern by itself, drawn and never sent, while it is not Running. Never in an exported plug-in.' },
];

// The Drum Pads' motion (utils/drumPadMotion.js), in Preview and the player, never sent.
export const DRUM_PAD_MOTION_FIELDS = [
  { key: 'flash', kind: 'toggle', label: 'Flash', span: 1, defaultOn: false, hint: 'A struck pad lights white and fades.' },
  { key: 'ripple', kind: 'toggle', label: 'Ripple', span: 1, defaultOn: false, hint: 'A ring spreads from where the pad was struck.' },
  { key: 'press', kind: 'toggle', label: 'Press', span: 1, defaultOn: false, hint: 'A struck pad sinks under the hit and springs back.' },
  { key: 'splash', kind: 'toggle', label: 'Splash', span: 1, defaultOn: false, hint: 'A struck pad\'s light spills onto the pads around it.' },
  { key: 'velocityLight', kind: 'toggle', label: 'Velocity light', span: 1, defaultOn: false, hint: 'A held pad is lit as brightly as it was struck.' },
  { key: 'afterglow', kind: 'toggle', label: 'Afterglow', span: 1, defaultOn: false, hint: 'A pad stays warm a moment after it is let go.' },
  { key: 'heat', kind: 'toggle', label: 'Heat', span: 1, defaultOn: false, hint: 'Pads warm by how often they are struck, and cool again; a bar at the foot says how warm.' },
  { key: 'chokeSnuff', kind: 'toggle', label: 'Choke snuff', span: 1, defaultOn: false, hint: 'A pad cut by its choke group is pinched out.' },
  { key: 'rollStrobe', kind: 'toggle', label: 'Roll strobe', span: 1, defaultOn: false, hint: 'Each restrike of a roll strobes the pad.' },
  { key: 'flamFlash', kind: 'toggle', label: 'Flam', span: 1, defaultOn: false, hint: 'A flam\'s grace note is drawn as a ghost of the pad, just before the hit.' },
  { key: 'nameThrown', kind: 'toggle', label: 'Name thrown', span: 1, defaultOn: false, hint: 'The drum\'s name is thrown up off the pad as it is struck.' },
  { key: 'velocityThrown', kind: 'toggle', label: 'Velocity thrown', span: 1, defaultOn: false, hint: 'How hard, thrown up from where the pad was struck.' },
  { key: 'headerTicker', kind: 'toggle', label: 'Header ticker', span: 1, defaultOn: false, hint: 'The last hit slides into the header.' },
  { key: 'demo', kind: 'select', label: 'Demo', span: 1, default: 'off', table: DRUM_DEMOS, hint: 'A groove struck by itself in Preview: drawn, never sent, never in an exported plug-in. A hand takes it over.',
    options: DRUM_DEMOS.map((value) => [value, DRUM_DEMO_LABELS[value]]) },
];

// The Panic's motion (utils/panicMotion.js), drawn in Preview and the player, never sent.
// The Group's and the Container's motion (utils/frameMotion.js), drawn in Preview and the player.
export const FRAME_MOTION_FIELDS = [
  { key: 'trace', kind: 'toggle', label: 'Trace', span: 1, defaultOn: false, hint: 'A light running round the border.' },
  { key: 'brackets', kind: 'toggle', label: 'Brackets', span: 1, defaultOn: false, hint: 'Brackets drawn in at the corners as the panel opens.' },
  { key: 'glow', kind: 'toggle', label: 'Glow', span: 1, defaultOn: false, hint: 'The border glowing, breathing.' },
  { key: 'lit', kind: 'toggle', label: 'Lit', span: 1, defaultOn: false, hint: 'The frame lit while a hand is on something inside it.' },
  { key: 'cascade', kind: 'toggle', label: 'Cascade', span: 1, defaultOn: false, hint: 'What it holds arriving one after another as the panel opens.' },
  {
    key: 'demo', kind: 'select', label: 'Demo', span: 2, default: 'off', table: FRAME_DEMOS,
    hint: 'In Preview only: a light going from one control inside to the next (Spotlight). A hand inside takes it over; back a while after. Never in an exported plug-in.',
    options: FRAME_DEMOS.map((demo) => [demo, FRAME_DEMO_LABELS[demo]]),
  },
];

// The Image's motion (utils/imageMotion.js), drawn in Preview and the player. An Image sends nothing.
export const IMAGE_MOTION_FIELDS = [
  { key: 'drift', kind: 'toggle', label: 'Drift', span: 1, defaultOn: false, hint: 'The picture slowly zooming and panning across.' },
  { key: 'develop', kind: 'toggle', label: 'Develop', span: 1, defaultOn: false, hint: 'From grey, soft and pale to itself as the panel opens.' },
  { key: 'reveal', kind: 'toggle', label: 'Reveal', span: 1, defaultOn: false, hint: 'Wiped on as the panel opens.' },
  { key: 'sheen', kind: 'toggle', label: 'Sheen', span: 1, defaultOn: false, hint: 'A sheen sweeping across now and then.' },
  { key: 'tilt', kind: 'toggle', label: 'Tilt', span: 1, defaultOn: false, hint: 'Tilting toward the pointer, a glare where it is.' },
  {
    key: 'demo', kind: 'select', label: 'Demo', span: 2, default: 'off', table: IMAGE_DEMOS,
    hint: 'In Preview only: a hand going round over the picture, tilting it (Look around). A pointer over it takes it over; back a while after. Never in an exported plug-in.',
    options: IMAGE_DEMOS.map((demo) => [demo, IMAGE_DEMO_LABELS[demo]]),
  },
];

// The Scroll area's motion (utils/scrollMotion.js), drawn in Preview and the player. Only the wheel, the bar
// or a binding moves the position sent; the glide's, the spring's and the Demo's are drawn.
export const SCROLL_MOTION_FIELDS = [
  { key: 'glide', kind: 'toggle', label: 'Glide', span: 1, defaultOn: false, hint: 'The content gliding to where the wheel or the bar takes it.' },
  { key: 'bounce', kind: 'toggle', label: 'Spring', span: 1, defaultOn: false, hint: 'The content giving a little past an end the wheel pushes on, and springing back.' },
  { key: 'edgeFade', kind: 'toggle', label: 'Fade', span: 1, defaultOn: false, hint: 'The content fading out at an edge with more past it.' },
  { key: 'thumbGlow', kind: 'toggle', label: 'Light', span: 1, defaultOn: false, hint: 'The thumb lit while it scrolls.' },
  { key: 'readout', kind: 'toggle', label: 'Readout', span: 1, defaultOn: false, hint: 'How far it has got, as a percentage in the corner.' },
  { key: 'hint', kind: 'toggle', label: 'Hint', span: 1, defaultOn: false, hint: 'A chevron at the far edge saying there is more, until it is first scrolled.' },
  {
    key: 'demo', kind: 'select', label: 'Demo', span: 2, default: 'off', table: SCROLL_DEMOS,
    hint: 'In Preview only: the content browsed a view at a time (Browse) or drifting end to end (Drift), drawn, never sent. A hand on it takes it over; back a while after. Never in an exported plug-in.',
    options: SCROLL_DEMOS.map((demo) => [demo, SCROLL_DEMO_LABELS[demo]]),
  },
];

// The Tab container's motion (utils/tabMotion.js), drawn in Preview and the player. Only a hand on a tab (or
// a binding) changes the page sent; the Demo's pages are drawn.
export const TAB_MOTION_FIELDS = [
  { key: 'indicator', kind: 'toggle', label: 'Slide', span: 1, defaultOn: false, hint: 'A bar sliding along the strip to the tab showing.' },
  { key: 'tabFlash', kind: 'toggle', label: 'Flash', span: 1, defaultOn: false, hint: 'The new tab flashing.' },
  { key: 'tabRipple', kind: 'toggle', label: 'Ring', span: 1, defaultOn: false, hint: 'A ring spreading from the new tab.' },
  { key: 'pageSlide', kind: 'toggle', label: 'Slide in', span: 1, defaultOn: false, hint: 'The page sliding in from the side it went.' },
  { key: 'pageFade', kind: 'toggle', label: 'Fade in', span: 1, defaultOn: false, hint: 'The page fading in.' },
  { key: 'nameThrown', kind: 'toggle', label: 'Name', span: 1, defaultOn: false, hint: "The page's name thrown up over it." },
  { key: 'pageDots', kind: 'toggle', label: 'Dots', span: 1, defaultOn: false, hint: 'A dot per page along its foot, the one showing drawn long.' },
  {
    key: 'demo', kind: 'select', label: 'Demo', span: 2, default: 'off', table: TAB_DEMOS,
    hint: 'In Preview only: the pages in turn (Tour), drawn, never sent. A hand on the container takes it over; back a while after. Never in an exported plug-in.',
    options: TAB_DEMOS.map((demo) => [demo, TAB_DEMO_LABELS[demo]]),
  },
];

// The Menu Bar's motion (utils/menuBarMotion.js), drawn in Preview and the player. Only a hand or a key on
// the bar opens a menu; the Demo's titles are drawn lit, never opened.
export const MENU_BAR_MOTION_FIELDS = [
  { key: 'indicator', kind: 'toggle', label: 'Slide', span: 1, defaultOn: false, hint: 'A line sliding along the bar to the title lit: under the pointer, under the keys, or open.' },
  { key: 'titleFlash', kind: 'toggle', label: 'Flash', span: 1, defaultOn: false, hint: 'The title whose menu opens flashing.' },
  { key: 'titleRipple', kind: 'toggle', label: 'Ring', span: 1, defaultOn: false, hint: 'A ring spreading from the title whose menu opens.' },
  {
    key: 'demo', kind: 'select', label: 'Demo', span: 2, default: 'off', table: MENU_BAR_DEMOS,
    hint: 'In Preview only: the titles lit in turn (Tour), as if each were opened, drawn, never opened. A hand on the bar takes it over; back a while after. Never in an exported plug-in.',
    options: MENU_BAR_DEMOS.map((demo) => [demo, MENU_BAR_DEMO_LABELS[demo]]),
  },
];

// The Shape's motion (utils/shapeMotion.js), drawn in Preview and the player. A Shape sends nothing.
export const SHAPE_MOTION_FIELDS = [
  { key: 'drawOn', kind: 'toggle', label: 'Draw on', span: 1, defaultOn: false, hint: 'The outline drawn on as the panel opens.' },
  { key: 'dashMarch', kind: 'toggle', label: 'March', span: 1, defaultOn: false, hint: 'Dashes marching round the outline.' },
  { key: 'trace', kind: 'toggle', label: 'Trace', span: 1, defaultOn: false, hint: 'A bright trace running along the outline.' },
  { key: 'spin', kind: 'toggle', label: 'Spin', span: 1, defaultOn: false, hint: 'Turning slowly about its centre.' },
  { key: 'ripple', kind: 'toggle', label: 'Ripple', span: 1, defaultOn: false, hint: 'Rings of its outline spreading from it now and then.' },
  { key: 'glow', kind: 'toggle', label: 'Glow', span: 1, defaultOn: false, hint: 'A glow breathing about it.' },
  {
    key: 'demo', kind: 'select', label: 'Demo', span: 2, default: 'off', table: SHAPE_DEMOS,
    hint: 'In Preview only: the shape going through other kinds and back to its own (Morph). Changes written to it take it over; back a while after. Never in an exported plug-in.',
    options: SHAPE_DEMOS.map((demo) => [demo, SHAPE_DEMO_LABELS[demo]]),
  },
];

// The Progress bar's motion (utils/progressMotion.js), drawn in Preview and the player. A bar sends nothing.
export const PROGRESS_MOTION_FIELDS = [
  { key: 'stripes', kind: 'toggle', label: 'Stripes', span: 1, defaultOn: false, hint: 'Stripes running along the fill.' },
  { key: 'shimmer', kind: 'toggle', label: 'Shimmer', span: 1, defaultOn: false, hint: 'A light sweeping along the fill now and then.' },
  { key: 'doneFlash', kind: 'toggle', label: 'Done flash', span: 1, defaultOn: false, hint: 'The bar flashing as it fills.' },
  { key: 'milestones', kind: 'toggle', label: 'Marks', span: 1, defaultOn: false, hint: 'A mark at each quarter, lit as the fill passes it.' },
  { key: 'percent', kind: 'toggle', label: 'Percent', span: 1, defaultOn: false, hint: 'The percentage riding at the fill\'s end.' },
  {
    key: 'demo', kind: 'select', label: 'Demo', span: 2, default: 'off', table: PROGRESS_DEMOS,
    hint: 'In Preview only: the bar loading by itself (Load) or a stage at a time (Stages), as a test signal is, until a value is given to it. Never in an exported plug-in.',
    options: PROGRESS_DEMOS.map((demo) => [demo, PROGRESS_DEMO_LABELS[demo]]),
  },
];

// The Number's and the Range's motion (utils/spinnerMotion.js), drawn in Preview and the player, never sent.
export const SPINNER_MOTION_FIELDS = [
  { key: 'fieldFlash', kind: 'toggle', label: 'Field flash', span: 1, defaultOn: false, hint: 'The field flashing as the value changes.' },
  { key: 'oldValue', kind: 'toggle', label: 'Old value', span: 1, defaultOn: false, hint: 'The old number floating away the way the value went: up as it rises, down as it falls.' },
  { key: 'riseGlow', kind: 'toggle', label: 'Edge glow', span: 1, defaultOn: false, hint: 'The field\'s edge glowing on the side the value went.' },
  { key: 'stepFlash', kind: 'toggle', label: 'Step flash', span: 1, defaultOn: false, hint: 'The stepper the value went by (− or +) flashing.' },
  { key: 'deltaThrown', kind: 'toggle', label: 'Throw', span: 1, defaultOn: false, hint: 'The change thrown up from the field, +1 or −3.' },
  { key: 'rangeBar', kind: 'toggle', label: 'Bar', span: 1, defaultOn: false, hint: 'A bar along the foot: filled to the value (a Number), or from low to high (a Range).' },
  {
    key: 'demo', kind: 'select', label: 'Demo', span: 2, default: 'off', table: SPINNER_DEMOS,
    hint: 'In Preview only: the value counted a few steps up and back (Count) or wandering (Wander), drawn, never sent, until you press it; back a while after. Never in an exported plug-in.',
    options: SPINNER_DEMOS.map((demo) => [demo, SPINNER_DEMO_LABELS[demo]]),
  },
];

// The Text input's motion (utils/textInputMotion.js), drawn in Preview and the player, never sent. The
// Demo's words are the section editor's own (sections/TextInputEditor.svelte).
export const TEXT_INPUT_MOTION_FIELDS = [
  { key: 'focusRing', kind: 'toggle', label: 'Focus ring', span: 1, defaultOn: false, hint: 'A ring round the field while it has focus.' },
  { key: 'focusLine', kind: 'toggle', label: 'Focus line', span: 1, defaultOn: false, hint: 'A line drawn on under the field while it has focus.' },
  { key: 'floatLabel', kind: 'toggle', label: 'Float name', span: 1, defaultOn: false, hint: 'The field\'s name (its placeholder) floated above it while there are words in it, where the placeholder would be hidden.' },
  { key: 'keyFlash', kind: 'toggle', label: 'Key flash', span: 1, defaultOn: false, hint: 'The field\'s edge flashing at each key.' },
  { key: 'letterCount', kind: 'toggle', label: 'Count', span: 1, defaultOn: false, hint: 'The count of letters in the field, at its right end.' },
  { key: 'commitFlash', kind: 'toggle', label: 'Commit flash', span: 1, defaultOn: false, hint: 'The field flashing as a commit (Enter, or leaving it) lands.' },
  {
    key: 'demo', kind: 'select', label: 'Demo', span: 2, default: 'off', table: TEXT_INPUT_DEMOS,
    hint: 'In Preview only: words typed into the field a letter at a time (Type) or set one after another (Words), drawn, never sent, until you click into it; back a while after. Never in an exported plug-in.',
    options: TEXT_INPUT_DEMOS.map((demo) => [demo, TEXT_INPUT_DEMO_LABELS[demo]]),
  },
];

// The Listbox's motion (utils/listboxMotion.js), drawn in Preview and the player, never sent. Its hover and
// selection animations are its own older settings, in its editor's Interaction and Selection.
export const LISTBOX_MOTION_FIELDS = [
  { key: 'pickFlash', kind: 'toggle', label: 'Pick flash', span: 1, defaultOn: false, hint: 'The picked row flashing as the pick lands.' },
  { key: 'pickPulse', kind: 'toggle', label: 'Pick pulse', span: 1, defaultOn: false, hint: 'The picked row breathing while it is picked.' },
  { key: 'cascade', kind: 'toggle', label: 'Cascade', span: 1, defaultOn: false, hint: 'The rows arriving one after another as the panel opens.' },
  {
    key: 'demo', kind: 'select', label: 'Demo', span: 2, default: 'off', table: LISTBOX_DEMOS,
    hint: 'In Preview only: the highlight walked down the list and a row picked now and then (Browse), or any other row picked (Jump), drawn, never sent, until the pointer is over the list; back a while after. Never in an exported plug-in.',
    options: LISTBOX_DEMOS.map((demo) => [demo, LISTBOX_DEMO_LABELS[demo]]),
  },
];

// The Combobox's motion (utils/comboboxMotion.js), drawn in Preview and the player, never sent.
export const COMBOBOX_MOTION_FIELDS = [
  { key: 'arrowTurn', kind: 'toggle', label: 'Arrow turn', span: 1, defaultOn: false, hint: 'The arrow turned over while the list is open.' },
  { key: 'listDrop', kind: 'toggle', label: 'Drop', span: 1, defaultOn: false, hint: 'The list dropping open from the box, its rows arriving one after another.' },
  { key: 'highlightGlide', kind: 'toggle', label: 'Glide', span: 1, defaultOn: false, hint: 'The highlight gliding from row to row under the pointer and the keys.' },
  { key: 'pickFlash', kind: 'toggle', label: 'Pick flash', span: 1, defaultOn: false, hint: 'The box flashing as a choice lands.' },
  { key: 'optionDots', kind: 'toggle', label: 'Dots', span: 1, defaultOn: false, hint: 'A dot for each option along the foot, the chosen one lit. Up to twelve options.' },
  { key: 'optionCount', kind: 'toggle', label: 'Count', span: 1, defaultOn: false, hint: 'The choice\'s place among the options, 3/8, on the corner.' },
  {
    key: 'demo', kind: 'select', label: 'Demo', span: 2, default: 'off', table: COMBOBOX_DEMOS,
    hint: 'In Preview only: an option chosen now and then, the next in turn (Step) or any other (Jump), drawn, never sent, until you open the list or choose; back a while after. Never in an exported plug-in.',
    options: COMBOBOX_DEMOS.map((demo) => [demo, COMBOBOX_DEMO_LABELS[demo]]),
  },
];

// The Label's motion (utils/labelMotion.js), drawn in Preview and the player, never sent. Its words for the
// Demo and the marker's colour are the section editor's own (sections/LabelEditor.svelte).
export const LABEL_MOTION_FIELDS = [
  { key: 'inkUnderline', kind: 'toggle', label: 'Underline', span: 1, defaultOn: false, hint: 'An underline drawn on under the words as they arrive and each time they change.' },
  { key: 'marker', kind: 'toggle', label: 'Marker', span: 1, defaultOn: false, hint: 'A highlighter stroke swept on behind the words as they arrive and change.' },
  { key: 'caret', kind: 'toggle', label: 'Caret', span: 1, defaultOn: false, hint: 'A caret blinking after the last letter, as on a line being typed.' },
  { key: 'marquee', kind: 'toggle', label: 'Marquee', span: 1, defaultOn: false, hint: 'Words too long for the label scrolled across and back, resting at each end. One line: the words do not wrap.' },
  {
    key: 'demo', kind: 'select', label: 'Demo', span: 2, default: 'off', table: LABEL_DEMOS,
    hint: 'In Preview only: the words changed one after another (Words) or typed and taken back (Type), so what plays as they change plays. Words written to it by a script take it over; back a while after. Never in an exported plug-in.',
    options: LABEL_DEMOS.map((demo) => [demo, LABEL_DEMO_LABELS[demo]]),
  },
];

export const PANIC_MOTION_FIELDS = [
  { key: 'hazard', kind: 'toggle', label: 'Hazard', span: 1, defaultOn: false, hint: 'Hazard stripes running round the border.' },
  { key: 'beacon', kind: 'toggle', label: 'Beacon', span: 1, defaultOn: false, hint: 'A beacon glowing slowly round it, armed.' },
  { key: 'scopeTicks', kind: 'toggle', label: 'Scope ticks', span: 1, defaultOn: false, hint: 'A tick for each of the sixteen channels, lit for those it will silence.' },
  { key: 'shockwave', kind: 'toggle', label: 'Shockwave', span: 1, defaultOn: false, hint: 'A shockwave spreading from the button as it fires.' },
  { key: 'channelSweep', kind: 'toggle', label: 'Sweep', span: 1, defaultOn: false, hint: 'The channels lit one after another as it sends to each.' },
  { key: 'sentTick', kind: 'toggle', label: 'Sent tick', span: 1, defaultOn: false, hint: 'A tick and "sent" after it fires, fading.' },
  {
    key: 'demo', kind: 'select', label: 'Demo', span: 2, default: 'off', table: PANIC_DEMOS,
    hint: 'In Preview only: a fire drill, the button pressed now and then by a hand drawn as one, never sent, until it is pressed for real; back a while after. Never in an exported plug-in.',
    options: PANIC_DEMOS.map((demo) => [demo, PANIC_DEMO_LABELS[demo]]),
  },
];

// The Numpad's motion (utils/numpadMotion.js), drawn in Preview and the player, never sent.
export const NUMPAD_MOTION_FIELDS = [
  { key: 'pressFlash', kind: 'toggle', label: 'Press flash', span: 1, defaultOn: false, hint: 'A key flashing as it is pressed.' },
  { key: 'keyRipple', kind: 'toggle', label: 'Ripple', span: 1, defaultOn: false, hint: 'A ring spreading from the key pressed.' },
  { key: 'digitFlight', kind: 'toggle', label: 'Digit flight', span: 1, defaultOn: false, hint: 'The digit typed flying up to the readout.' },
  { key: 'cursor', kind: 'toggle', label: 'Cursor', span: 1, defaultOn: false, hint: 'A cursor blinking after the entry while typing.' },
  { key: 'commitFlash', kind: 'toggle', label: 'Commit flash', span: 1, defaultOn: false, hint: 'The readout flashing as Enter commits, and shaking when a value is refused.' },
  { key: 'valueRoll', kind: 'toggle', label: 'Roll', span: 1, defaultOn: false, hint: 'The value committed rolling in, a digit at a time from the right.' },
  { key: 'rangeBar', kind: 'toggle', label: 'Range', span: 1, defaultOn: false, hint: 'A bar under the readout of where the value sits between Min and Max.' },
  {
    key: 'demo', kind: 'select', label: 'Demo', span: 2, default: 'off', table: NUMPAD_DEMOS,
    hint: 'In Preview only: typing by itself, never sent, until a key is pressed; back a while after. Never in an exported plug-in.',
    options: NUMPAD_DEMOS.map((demo) => [demo, NUMPAD_DEMO_LABELS[demo]]),
  },
];

// The Constraint's motion (utils/constraintMotion.js), drawn in Preview and the player, never sent.
export const CONSTRAINT_MOTION_FIELDS = [
  { key: 'pushArrows', kind: 'toggle', label: 'Push', span: 1, defaultOn: false, hint: 'An arrow on each bar the rule pushed, the way it went.' },
  { key: 'sumStack', kind: 'toggle', label: 'Stack', span: 1, defaultOn: false, hint: 'A sum\'s members stacked to their total along the foot.' },
  { key: 'chainPulse', kind: 'toggle', label: 'Chain pulse', span: 1, defaultOn: false, hint: 'Light along the chain from the bar that moved to the others.' },
  { key: 'badgeFlash', kind: 'toggle', label: 'Badge flash', span: 1, defaultOn: false, hint: 'The rule\'s badge flashing as it moves the others.' },
  { key: 'ghosts', kind: 'toggle', label: 'Ghosts', span: 1, defaultOn: false, hint: 'Each bar\'s height before a move, left as a line, fading.' },
  { key: 'driverGlow', kind: 'toggle', label: 'Glow', span: 1, defaultOn: false, hint: 'The bar a hand drives, glowing.' },
  { key: 'deltas', kind: 'toggle', label: 'Deltas', span: 1, defaultOn: false, hint: 'Each bar\'s change written over it, in hundredths.' },
  {
    key: 'demo', kind: 'select', label: 'Demo', span: 2, default: 'off', table: CONSTRAINT_DEMOS,
    hint: 'In Preview only: the bars dragged by themselves, never sent, until a hand takes a bar; back a while after. Never in an exported plug-in.',
    options: CONSTRAINT_DEMOS.map((demo) => [demo, CONSTRAINT_DEMO_LABELS[demo]]),
  },
];

// The Split Zone's motion (utils/splitZoneMotion.js), drawn in Preview and the player, never sent.
export const SPLIT_ZONE_MOTION_FIELDS = [
  { key: 'routeLines', kind: 'toggle', label: 'Lines', span: 1, defaultOn: false, hint: 'A line from each key held up to the zone that takes it.' },
  { key: 'bandFlash', kind: 'toggle', label: 'Band flash', span: 1, defaultOn: false, hint: 'The zone\'s band flashing as it takes a note.' },
  { key: 'channelThrown', kind: 'toggle', label: 'Channel thrown', span: 1, defaultOn: false, hint: 'The zone\'s channel and transposition thrown up as a note goes to it.' },
  { key: 'landing', kind: 'toggle', label: 'Landing', span: 1, defaultOn: false, hint: 'The key a transposed note lands on, ringed in its zone\'s colour.' },
  { key: 'edgeMarks', kind: 'toggle', label: 'Edges', span: 1, defaultOn: false, hint: 'The split points marked in the band strip, ready to drag.' },
  { key: 'zoneTint', kind: 'toggle', label: 'Tint', span: 1, defaultOn: false, hint: 'Each zone\'s keys tinted its colour.' },
  { key: 'bandCounts', kind: 'toggle', label: 'Counts', span: 1, defaultOn: false, hint: 'Each band counting the notes it is playing.' },
  {
    key: 'demo', kind: 'select', label: 'Demo', span: 2, default: 'off', table: SPLIT_DEMOS,
    hint: 'In Preview only: notes played across the zones, or the split dragged, never sent, until a key goes down or a split point is grabbed; back a while after. Never in an exported plug-in.',
    options: SPLIT_DEMOS.map((demo) => [demo, SPLIT_DEMO_LABELS[demo]]),
  },
];

// The Harmoniser's motion (utils/harmoniserMotion.js), drawn in Preview and the player, never sent.
export const HARMONISER_MOTION_FIELDS = [
  { key: 'bloom', kind: 'toggle', label: 'Bloom', span: 1, defaultOn: false, hint: 'The added notes blooming out from the one played, nearest first.' },
  { key: 'arcs', kind: 'toggle', label: 'Arcs', span: 1, defaultOn: false, hint: 'Arcs from the played key to each key the harmony adds.' },
  { key: 'nameThrown', kind: 'toggle', label: 'Name thrown', span: 1, defaultOn: false, hint: 'The chord\'s name thrown up as it changes.' },
  { key: 'intervals', kind: 'toggle', label: 'Intervals', span: 1, defaultOn: false, hint: 'Each added key marked with its interval from the played note.' },
  { key: 'keyGlow', kind: 'toggle', label: 'Glow', span: 1, defaultOn: false, hint: 'The sounding keys glowing.' },
  { key: 'releaseFade', kind: 'toggle', label: 'Release', span: 1, defaultOn: false, hint: 'A chord let go fading out rather than snapping off.' },
  { key: 'noteNames', kind: 'toggle', label: 'Note names', span: 1, defaultOn: false, hint: 'Each sounding key\'s note name at its foot.' },
  {
    key: 'demo', kind: 'select', label: 'Demo', span: 2, default: 'off', table: HARMONISER_DEMOS,
    hint: 'In Preview only: notes played by themselves and harmonised, never sent, until a key goes down; back a while after. Never in an exported plug-in.',
    options: HARMONISER_DEMOS.map((demo) => [demo, HARMONISER_DEMO_LABELS[demo]]),
  },
];

// The Setlist's motion (utils/setlistMotion.js), drawn in Preview and the player, never sent.
export const SETLIST_MOTION_FIELDS = [
  { key: 'slide', kind: 'toggle', label: 'Slide', span: 1, defaultOn: false, hint: 'The highlight sliding from the old scene to the new one.' },
  { key: 'changeFlash', kind: 'toggle', label: 'Flash', span: 1, defaultOn: false, hint: 'The new scene flashing as it is called.' },
  { key: 'nameThrown', kind: 'toggle', label: 'Name thrown', span: 1, defaultOn: false, hint: 'The new scene\'s name thrown up across the list.' },
  { key: 'changeLamp', kind: 'toggle', label: 'Lamp', span: 1, defaultOn: false, hint: 'The header\'s lamp flaring at each change.' },
  { key: 'upNext', kind: 'toggle', label: 'Up next', span: 1, defaultOn: false, hint: 'The scene after this one outlined, pulsing.' },
  { key: 'progress', kind: 'toggle', label: 'Progress', span: 1, defaultOn: false, hint: 'A bar under the header of how far through the set.' },
  { key: 'tempoPulse', kind: 'toggle', label: 'Tempo pulse', span: 1, defaultOn: false, hint: 'A dot on the current scene beating at its tempo.' },
  {
    key: 'demo', kind: 'select', label: 'Demo', span: 2, default: 'off', table: SETLIST_DEMOS,
    hint: 'In Preview only: the setlist moved by itself, never a scene recalled, until a hand clicks a row; back a while after. Never in an exported plug-in.',
    options: SETLIST_DEMOS.map((demo) => [demo, SETLIST_DEMO_LABELS[demo]]),
  },
];

// The Phrase's motion (utils/phraseMotion.js), drawn in Preview and the player, never sent.
export const PHRASE_MOTION_FIELDS = [
  { key: 'columnGlow', kind: 'toggle', label: 'Column glow', span: 1, defaultOn: false, hint: 'The playing column lit and outlined.' },
  { key: 'noteFlash', kind: 'toggle', label: 'Note flash', span: 1, defaultOn: false, hint: 'Each note flashing as it plays.' },
  { key: 'headTrail', kind: 'toggle', label: 'Trail', span: 1, defaultOn: false, hint: 'The columns just played lit behind the head, fading.' },
  { key: 'noteThrown', kind: 'toggle', label: 'Note thrown', span: 1, defaultOn: false, hint: 'Each note\'s name thrown up from its cell as it plays.' },
  { key: 'contour', kind: 'toggle', label: 'Contour', span: 1, defaultOn: false, hint: 'A line through the melody: the highest note of each step, in time.' },
  { key: 'rowLight', kind: 'toggle', label: 'Row light', span: 1, defaultOn: false, hint: 'The gutter\'s label lit for each row sounding.' },
  { key: 'barFlash', kind: 'toggle', label: 'Bar flash', span: 1, defaultOn: false, hint: 'The bar line flashing as the head crosses it.' },
  { key: 'velocityBars', kind: 'toggle', label: 'Velocity', span: 1, defaultOn: false, hint: 'Each note\'s velocity drawn as a bar in its cell.' },
  {
    key: 'demo', kind: 'select', label: 'Demo', span: 2, default: 'off', table: PHRASE_DEMOS,
    hint: 'In Preview only: a pattern drawn by itself, never played, until a hand paints the grid; back a while after. Never in an exported plug-in.',
    options: PHRASE_DEMOS.map((demo) => [demo, PHRASE_DEMO_LABELS[demo]]),
  },
];

// The Router's motion (utils/routerMotion.js), drawn in Preview and the player, never sent.
export const ROUTER_MOTION_FIELDS = [
  { key: 'inputHistory', kind: 'toggle', label: 'History', span: 1, defaultOn: false, hint: 'The input\'s last two seconds drawn across its bar.' },
  { key: 'sourceLamp', kind: 'toggle', label: 'Lamp', span: 1, defaultOn: false, hint: 'The source\'s lamp flaring as the input moves.' },
  { key: 'inputValue', kind: 'toggle', label: 'Value', span: 1, defaultOn: false, hint: 'The input as the controller sends it, 0 to 127, in its bar.' },
  { key: 'curveTrace', kind: 'toggle', label: 'Trace', span: 1, defaultOn: false, hint: 'The output\'s path along the curve, fading.' },
  { key: 'curveGlow', kind: 'toggle', label: 'Curve light', span: 1, defaultOn: false, hint: 'The curve lit up to where the input is.' },
  { key: 'nodeFlash', kind: 'toggle', label: 'Node flash', span: 1, defaultOn: false, hint: 'A curve node flashing as the input passes it.' },
  { key: 'laneWires', kind: 'toggle', label: 'Wires', span: 1, defaultOn: false, hint: 'Wires from the curve\'s output to each lane, lit as the value flows.' },
  { key: 'peakHold', kind: 'toggle', label: 'Peak hold', span: 1, defaultOn: false, hint: 'Each lane\'s peak held a moment, then falling.' },
  { key: 'laneGlow', kind: 'toggle', label: 'Lane glow', span: 1, defaultOn: false, hint: 'Each lane glowing with what it sends.' },
  {
    key: 'demo', kind: 'select', label: 'Demo', span: 2, default: 'off', table: ROUTER_DEMOS,
    hint: 'In Preview only: the input moved by itself, never sent, until a hand takes a curve node or a real controller drives it; back a while after. Never in an exported plug-in.',
    options: ROUTER_DEMOS.map((demo) => [demo, ROUTER_DEMO_LABELS[demo]]),
  },
];

// The Timbre's motion (utils/timbreMotion.js), drawn in Preview and the player, never sent.
export const TIMBRE_MOTION_FIELDS = [
  { key: 'puckTrail', kind: 'toggle', label: 'Trail', span: 1, defaultOn: false, hint: 'The puck\'s path left behind it, fading.' },
  { key: 'puckRipple', kind: 'toggle', label: 'Ripple', span: 1, defaultOn: false, hint: 'Ripples from the puck as it travels.' },
  { key: 'puckTint', kind: 'toggle', label: 'Tint', span: 1, defaultOn: false, hint: 'The puck\'s glow in the anchors\' colours, mixed as it blends them.' },
  { key: 'crosshair', kind: 'toggle', label: 'Crosshair', span: 1, defaultOn: false, hint: 'Lines from the puck to the axes, with where it reads on each.' },
  { key: 'weightLines', kind: 'toggle', label: 'Weights', span: 1, defaultOn: false, hint: 'A line from the puck to each anchor, as heavy as that anchor weighs in the blend.' },
  { key: 'anchorSwell', kind: 'toggle', label: 'Swell', span: 1, defaultOn: false, hint: 'Each anchor swelling with its share of the blend.' },
  { key: 'nameThrown', kind: 'toggle', label: 'Name thrown', span: 1, defaultOn: false, hint: 'The leading anchor\'s name thrown up as it takes the lead.' },
  { key: 'targetBars', kind: 'toggle', label: 'Target bars', span: 1, defaultOn: false, hint: 'A bar for each target along the top: what the pad sends.' },
  { key: 'blendRing', kind: 'toggle', label: 'Blend ring', span: 1, defaultOn: false, hint: 'A ring round the puck, divided between the anchors by their weights.' },
  {
    key: 'demo', kind: 'select', label: 'Demo', span: 2, default: 'off', table: TIMBRE_DEMOS,
    hint: 'In Preview only: the puck moved by itself, never sent, until a hand takes the puck or an anchor; back a while after. Never in an exported plug-in.',
    options: TIMBRE_DEMOS.map((demo) => [demo, TIMBRE_DEMO_LABELS[demo]]),
  },
];

// The Constellation's motion (utils/constellationMotion.js), drawn in Preview and the player, never sent.
export const CONSTELLATION_MOTION_FIELDS = [
  { key: 'probeTrail', kind: 'toggle', label: 'Trail', span: 1, defaultOn: false, hint: 'The probe\'s path left behind it, fading.' },
  { key: 'probeRipple', kind: 'toggle', label: 'Ripple', span: 1, defaultOn: false, hint: 'Ripples from the probe as it travels.' },
  { key: 'blendLines', kind: 'toggle', label: 'Weights', span: 1, defaultOn: false, hint: 'A line from the probe to each star, as heavy as that star weighs in the blend.' },
  { key: 'recallFlash', kind: 'toggle', label: 'Recall flash', span: 1, defaultOn: false, hint: 'The star the probe recalls flashes as the recall changes.' },
  { key: 'twinkle', kind: 'toggle', label: 'Twinkle', span: 1, defaultOn: false, hint: 'The stars twinkle, each at a pace of its own.' },
  { key: 'weightHalo', kind: 'toggle', label: 'Halo', span: 1, defaultOn: false, hint: 'Each star\'s halo as big as its share of the blend.' },
  { key: 'nameThrown', kind: 'toggle', label: 'Name thrown', span: 1, defaultOn: false, hint: 'The recalled star\'s name thrown up as it is picked.' },
  { key: 'targetBars', kind: 'toggle', label: 'Target bars', span: 1, defaultOn: false, hint: 'A bar for each target along the foot: what the map sends.' },
  { key: 'linkPulse', kind: 'toggle', label: 'Link pulse', span: 1, defaultOn: false, hint: 'Light travelling the links between stars.' },
  {
    key: 'demo', kind: 'select', label: 'Demo', span: 2, default: 'off', table: CONSTELLATION_DEMOS,
    hint: 'In Preview only: the probe moved by itself, never sent, until a hand takes the probe or a star; back a while after. Never in an exported plug-in.',
    options: CONSTELLATION_DEMOS.map((demo) => [demo, CONSTELLATION_DEMO_LABELS[demo]]),
  },
];

// The Kinetic's motion (utils/kineticMotion.js), drawn in Preview and the player, never sent.
export const KINETIC_MOTION_FIELDS = [
  { key: 'squash', kind: 'toggle', label: 'Squash', span: 1, defaultOn: false, hint: 'The ball stretched along its flight and squashed against the wall it hits.' },
  { key: 'speedGlow', kind: 'toggle', label: 'Heat', span: 1, defaultOn: false, hint: 'The ball glows hotter, its core whiter, the faster it goes.' },
  { key: 'ghosts', kind: 'toggle', label: 'Ghosts', span: 1, defaultOn: false, hint: 'Ghosts of the ball left behind it at intervals.' },
  { key: 'velocityArrow', kind: 'toggle', label: 'Arrow', span: 1, defaultOn: false, hint: 'An arrow the way the ball flies, as long as it is fast.' },
  { key: 'wallFlash', kind: 'toggle', label: 'Wall flash', span: 1, defaultOn: false, hint: 'The wall the ball hits flashes where it hit.' },
  { key: 'impactRing', kind: 'toggle', label: 'Impact ring', span: 1, defaultOn: false, hint: 'A ring spreads from where the ball hit.' },
  { key: 'bounceCount', kind: 'toggle', label: 'Bounces', span: 1, defaultOn: false, hint: 'The bounces counted in the corner.' },
  { key: 'crosshair', kind: 'toggle', label: 'Crosshair', span: 1, defaultOn: false, hint: 'Lines from the ball to the left edge and the foot: where its y and x are read.' },
  { key: 'speedMeter', kind: 'toggle', label: 'Speed meter', span: 1, defaultOn: false, hint: 'A meter at the right of how fast the ball goes: its speed port.' },
  { key: 'gateLamp', kind: 'toggle', label: 'Gate lamp', span: 1, defaultOn: false, hint: 'A lamp lit as the bounce gate fires.' },
  {
    key: 'demo', kind: 'select', label: 'Demo', span: 2, default: 'off', table: KINETIC_DEMOS,
    hint: 'In Preview only: a ball of its own, flung by a drawn hand or falling as the box tips, never sent, until a hand flings the real one; back a while after. Never in an exported plug-in.',
    options: KINETIC_DEMOS.map((demo) => [demo, KINETIC_DEMO_LABELS[demo]]),
  },
];

// The Orbit's motion (utils/orbitMotion.js), drawn in Preview and the player, never sent.
export const ORBIT_MOTION_FIELDS = [
  { key: 'pathArc', kind: 'toggle', label: 'Path arc', span: 1, defaultOn: false, hint: 'Each satellite\'s ring lit for a stretch behind it.' },
  { key: 'lapFlash', kind: 'toggle', label: 'Lap flash', span: 1, defaultOn: false, hint: 'A satellite\'s ring flashes as it comes round to where it started.' },
  { key: 'hubPulse', kind: 'toggle', label: 'Hub pulse', span: 1, defaultOn: false, hint: 'The hub pulses as each whole cycle begins.' },
  { key: 'edgeTicks', kind: 'toggle', label: 'Edge ticks', span: 1, defaultOn: false, hint: 'Ticks round the edge, lit as satellites pass them.' },
  { key: 'meters', kind: 'toggle', label: 'Meters', span: 1, defaultOn: false, hint: 'A meter for each satellite along the left edge: the value it sends.' },
  { key: 'peakSpark', kind: 'toggle', label: 'Peak spark', span: 1, defaultOn: false, hint: 'A spark where a satellite\'s output reaches the top of its swing.' },
  { key: 'shadow', kind: 'toggle', label: 'Shadow', span: 1, defaultOn: false, hint: 'Each satellite\'s shadow on the axis its output is read from: the side for y and sine, the foot for x.' },
  { key: 'scope', kind: 'toggle', label: 'Scope', span: 1, defaultOn: false, hint: 'Each output traced over the last second and a half, along the foot.' },
  { key: 'links', kind: 'toggle', label: 'Links', span: 1, defaultOn: false, hint: 'Lines between the satellites, brighter the closer they are.' },
  { key: 'lineUp', kind: 'toggle', label: 'Line-up', span: 1, defaultOn: false, hint: 'A flash from the hub where two satellites line up.' },
  {
    key: 'demo', kind: 'select', label: 'Demo', span: 2, default: 'off', table: ORBIT_DEMOS,
    hint: 'In Preview only: the orbit moved by itself, never sent, until a hand drags a satellite; back a while after. Never in an exported plug-in.',
    options: ORBIT_DEMOS.map((demo) => [demo, ORBIT_DEMO_LABELS[demo]]),
  },
];

// The Recorder's motion (utils/recorderMotion.js), drawn in Preview and the player, never a note sent.
export const RECORDER_MOTION_FIELDS = [
  { key: 'noteFlash', kind: 'toggle', label: 'Note flash', span: 1, defaultOn: false, hint: 'Each note lit as the playhead plays it.' },
  { key: 'headGlow', kind: 'toggle', label: 'Head glow', span: 1, defaultOn: false, hint: 'A glow along the playhead.' },
  { key: 'noteThrown', kind: 'toggle', label: 'Note thrown', span: 1, defaultOn: false, hint: 'Each note\'s name thrown up over it as it starts.' },
  { key: 'rowLight', kind: 'toggle', label: 'Row light', span: 1, defaultOn: false, hint: 'The row of each note sounding lit, and its name in the gutter.' },
  { key: 'recPulse', kind: 'toggle', label: 'Rec pulse', span: 1, defaultOn: false, hint: 'The face rimmed in red while it records, blinking while armed.' },
  { key: 'inkTip', kind: 'toggle', label: 'Ink', span: 1, defaultOn: false, hint: 'A bright tip on a note as it is played in.' },
  { key: 'passFade', kind: 'toggle', label: 'Layers', span: 1, defaultOn: false, hint: 'Older passes fading back under the newest as you overdub.' },
  { key: 'countInBig', kind: 'toggle', label: 'Count-in', span: 1, defaultOn: false, hint: 'The count-in\'s beats, large across the roll, while armed.' },
  { key: 'velocityStalks', kind: 'toggle', label: 'Velocity', span: 1, defaultOn: false, hint: 'A stalk under each note along the roll\'s foot, as tall as it was played.' },
  { key: 'contour', kind: 'toggle', label: 'Contour', span: 1, defaultOn: false, hint: 'The melody\'s line, through the notes in time.' },
  { key: 'seamFlash', kind: 'toggle', label: 'Loop seam', span: 1, defaultOn: false, hint: 'The roll flashes as the playhead comes round.' },
  {
    key: 'demo', kind: 'select', label: 'Demo', span: 2, default: 'off', table: RECORDER_DEMOS,
    hint: 'In Preview only: a take played, or counted in and recorded, by itself, no note sent, until a hand arms the recorder; back a while after. Never in an exported plug-in.',
    options: RECORDER_DEMOS.map((demo) => [demo, RECORDER_DEMO_LABELS[demo]]),
  },
];

// The Turing machine's motion (utils/turingMotion.js), drawn in Preview and the player, never sent.
export const TURING_MOTION_FIELDS = [
  { key: 'headGlow', kind: 'toggle', label: 'Head glow', span: 1, defaultOn: false, hint: 'A glow round the step playing.' },
  { key: 'stepFlash', kind: 'toggle', label: 'Step flash', span: 1, defaultOn: false, hint: 'Each step flashes as the head reaches it.' },
  { key: 'headTrail', kind: 'toggle', label: 'Trail', span: 1, defaultOn: false, hint: 'The steps just played lit behind the head, fading.' },
  { key: 'valueThrown', kind: 'toggle', label: 'Value thrown', span: 1, defaultOn: false, hint: 'Each step\'s value thrown up over it as it plays.' },
  { key: 'changeFlash', kind: 'toggle', label: 'Change flash', span: 1, defaultOn: false, hint: 'A step that changes by chance as it plays flashes.' },
  { key: 'changeGhost', kind: 'toggle', label: 'Ghost', span: 1, defaultOn: false, hint: 'A changed step\'s old height left outlined, fading.' },
  { key: 'lockMeter', kind: 'toggle', label: 'Lock', span: 1, defaultOn: false, hint: 'A padlock, shut when the loop is locked, and a meter of how locked it is.' },
  { key: 'loopSeam', kind: 'toggle', label: 'Loop seam', span: 1, defaultOn: false, hint: 'The field flashes as the head comes round to the first step.' },
  { key: 'gateFlash', kind: 'toggle', label: 'Gate flash', span: 1, defaultOn: false, hint: 'The gate\'s light flashes as a step opens it.' },
  { key: 'thresholdLine', kind: 'toggle', label: 'Threshold', span: 1, defaultOn: false, hint: 'The gate\'s threshold drawn across the bars, the parts above it outlined.' },
  { key: 'gateRing', kind: 'toggle', label: 'Gate ring', span: 1, defaultOn: false, hint: 'A ring spreading from the gate\'s light as it opens.' },
  {
    key: 'demo', kind: 'select', label: 'Demo', span: 2, default: 'off', table: TURING_DEMOS,
    hint: 'In Preview only: the register drawn by itself, never sent, until a hand paints the bars; back a while after. Never in an exported plug-in.',
    options: TURING_DEMOS.map((demo) => [demo, TURING_DEMO_LABELS[demo]]),
  },
];

// The Macro's motion (utils/macroMotion.js), drawn in Preview and the player, never sent.
export const MACRO_MOTION_FIELDS = [
  { key: 'ringGlow', kind: 'toggle', label: 'Ring glow', span: 1, defaultOn: false, hint: 'A glow along the ring, brighter the further it is turned.' },
  { key: 'ringTicks', kind: 'toggle', label: 'Ring ticks', span: 1, defaultOn: false, hint: 'Ticks round the ring, lit as the turn passes them.' },
  { key: 'turnTrail', kind: 'toggle', label: 'Trail', span: 1, defaultOn: false, hint: 'A trail behind the pointer as it turns, fading.' },
  { key: 'valueThrown', kind: 'toggle', label: 'Value thrown', span: 1, defaultOn: false, hint: 'The value thrown up over the knob as a hand lets go.' },
  { key: 'laneFlow', kind: 'toggle', label: 'Flow', span: 1, defaultOn: false, hint: 'Light running along each lane\'s bar the way it moves.' },
  { key: 'cascade', kind: 'toggle', label: 'Cascade', span: 1, defaultOn: false, hint: 'Each lane drawn following the turn a moment after the one above it. The numbers say where each really is.' },
  { key: 'reach', kind: 'toggle', label: 'Reach', span: 1, defaultOn: false, hint: 'All each lane can reach, as the knob goes end to end, outlined on its track.' },
  { key: 'curveDot', kind: 'toggle', label: 'Curve', span: 1, defaultOn: false, hint: 'The curve each lane follows drawn across its track, the knob along it, with a dot where it is.' },
  { key: 'wires', kind: 'toggle', label: 'Wires', span: 1, defaultOn: false, hint: 'A wire from the knob to each lane, lit while the lane moves.' },
  { key: 'endFlash', kind: 'toggle', label: 'End flash', span: 1, defaultOn: false, hint: 'A lane flashes as it reaches either end of its reach.' },
  { key: 'reverseMarks', kind: 'toggle', label: 'Reverse marks', span: 1, defaultOn: false, hint: 'Chevrons along a lane that goes the other way (a depth below 0), running back as the knob turns.' },
  {
    key: 'demo', kind: 'select', label: 'Demo', span: 2, default: 'off', table: MACRO_DEMOS,
    hint: 'In Preview only: the knob turned by itself, never sent, until a hand takes it; back a while after. Never in an exported plug-in.',
    options: MACRO_DEMOS.map((demo) => [demo, MACRO_DEMO_LABELS[demo]]),
  },
];

// The Looper's motion (utils/looperMotion.js), drawn in Preview and the player, never sent.
export const LOOPER_MOTION_FIELDS = [
  { key: 'lapFlash', kind: 'toggle', label: 'Lap flash', span: 1, defaultOn: false, hint: 'The lanes flash as the loop comes round.' },
  { key: 'playheadTrail', kind: 'toggle', label: 'Trail', span: 1, defaultOn: false, hint: 'A wash fading behind the playhead.' },
  { key: 'playedLit', kind: 'toggle', label: 'Played lit', span: 1, defaultOn: false, hint: 'The part of each take played this lap, lit.' },
  { key: 'lapLamps', kind: 'toggle', label: 'Lap lamps', span: 1, defaultOn: false, hint: 'Four lamps along the foot, one lit for each lap in turn.' },
  { key: 'beadGlow', kind: 'toggle', label: 'Bead glow', span: 1, defaultOn: false, hint: 'The dot on each take glows as high as the take is.' },
  { key: 'readout', kind: 'toggle', label: 'Readout', span: 1, defaultOn: false, hint: 'Each lane\'s value at the playhead, as a number at its top right.' },
  { key: 'peakSpark', kind: 'toggle', label: 'Peaks', span: 1, defaultOn: false, hint: 'A spark where a take turns, as the playhead passes it.' },
  { key: 'level', kind: 'toggle', label: 'Level', span: 1, defaultOn: false, hint: 'A level at each lane\'s end: the value it sends.' },
  { key: 'recGlow', kind: 'toggle', label: 'Rec glow', span: 1, defaultOn: false, hint: 'The lane being recorded, rimmed in red.' },
  { key: 'penTrail', kind: 'toggle', label: 'Pen', span: 1, defaultOn: false, hint: 'The pen\'s tip and its last stroke glowing as you record.' },
  { key: 'takeSwap', kind: 'toggle', label: 'Take swap', span: 1, defaultOn: false, hint: 'As you let go, the take you replaced fades out behind the new one.' },
  {
    key: 'demo', kind: 'select', label: 'Demo', span: 2, default: 'off', table: LOOPER_DEMOS,
    hint: 'In Preview only: takes drawn by themselves, never stored or sent, until a hand records; back a while after. Never in an exported plug-in.',
    options: LOOPER_DEMOS.map((demo) => [demo, LOOPER_DEMO_LABELS[demo]]),
  },
];

// The Matrix's motion (utils/matrixMotion.js), drawn in Preview and the player, never sent.
export const MATRIX_MOTION_FIELDS = [
  { key: 'routePulse', kind: 'toggle', label: 'Route pulse', span: 1, defaultOn: false, hint: 'A pulse along each route, from its source across to the cell and up to its destination, faster the deeper.' },
  { key: 'cellGlow', kind: 'toggle', label: 'Cell glow', span: 1, defaultOn: false, hint: 'Each cell glows as deep as its route.' },
  { key: 'sourcePulse', kind: 'toggle', label: 'Source pulse', span: 1, defaultOn: false, hint: 'A light beside each source\'s name, pulsing at a rate of its own.' },
  { key: 'destinationSum', kind: 'toggle', label: 'Sums', span: 1, defaultOn: false, hint: 'Under each destination\'s name, how much reaches it from every source.' },
  { key: 'valueThrown', kind: 'toggle', label: 'Value thrown', span: 1, defaultOn: false, hint: 'The amount thrown up as a hand lets go of a cell.' },
  { key: 'activeHalo', kind: 'toggle', label: 'Halo', span: 1, defaultOn: false, hint: 'The cell held lit, with its row and its column.' },
  { key: 'changeFlash', kind: 'toggle', label: 'Change flash', span: 1, defaultOn: false, hint: 'A cell set from outside (a script, the synth) flashes as it changes.' },
  {
    key: 'demo', kind: 'select', label: 'Demo', span: 2, default: 'off', table: MATRIX_DEMOS,
    hint: 'In Preview only: the amounts drawn moving by themselves, never sent, until a hand takes a cell; back a while after. Never in an exported plug-in.',
    options: MATRIX_DEMOS.map((demo) => [demo, MATRIX_DEMO_LABELS[demo]]),
  },
];

// The Transport's motion (utils/transportMotion.js), drawn in Preview and the player, never the clock.
export const TRANSPORT_MOTION_FIELDS = [
  { key: 'beatFlash', kind: 'toggle', label: 'Beat flash', span: 1, defaultOn: false, hint: 'The face flashes on each beat, harder on the first of the bar.' },
  { key: 'beatLamps', kind: 'toggle', label: 'Beat lamps', span: 1, defaultOn: false, hint: 'A lamp for each beat of the bar, the one it is on lit.' },
  { key: 'pendulum', kind: 'toggle', label: 'Pendulum', span: 1, defaultOn: false, hint: 'A metronome\'s needle beside the tempo, swinging beat to beat.' },
  { key: 'downbeatRing', kind: 'toggle', label: 'Bar ring', span: 1, defaultOn: false, hint: 'A ring from the play button as each bar begins.' },
  { key: 'barOdometer', kind: 'toggle', label: 'Odometer', span: 1, defaultOn: false, hint: 'The readout rolls over as each bar begins.' },
  { key: 'barProgress', kind: 'toggle', label: 'Progress', span: 1, defaultOn: false, hint: 'A line along the bottom filling through each bar.' },
  { key: 'loopSweep', kind: 'toggle', label: 'Loop sweep', span: 1, defaultOn: false, hint: 'Where it is in its loop, along the top. Its own loop only.' },
  { key: 'countInThrown', kind: 'toggle', label: 'Count thrown', span: 1, defaultOn: false, hint: 'The count-in\'s numbers thrown up over the face.' },
  { key: 'tempoPulse', kind: 'toggle', label: 'Tempo pulse', span: 1, defaultOn: false, hint: 'The tempo\'s numbers pulse on each beat.' },
  { key: 'swingLean', kind: 'toggle', label: 'Swing lean', span: 1, defaultOn: false, hint: 'The bar\'s eighths along the top, the off-beats as late as the swing plays them.' },
  {
    key: 'demo', kind: 'select', label: 'Demo', span: 2, default: 'off', table: TRANSPORT_DEMOS,
    hint: 'In Preview only: a clock drawn running at its tempo and through its loop, never the real one; Play runs the real one in its place. Never in an exported plug-in.',
    options: TRANSPORT_DEMOS.map((demo) => [demo, TRANSPORT_DEMO_LABELS[demo]]),
  },
];

// The Note Ribbon's motion (utils/noteRibbonMotion.js), drawn in Preview and the player, never sent.
export const NOTERIBBON_MOTION_FIELDS = [
  { key: 'zoneGlow', kind: 'toggle', label: 'Zone glow', span: 1, defaultOn: false, hint: 'The zone under the finger lights up.' },
  { key: 'trail', kind: 'toggle', label: 'Trail', span: 1, defaultOn: false, hint: 'A trail of where the finger slid, fading.' },
  { key: 'ripple', kind: 'toggle', label: 'Ripple', span: 1, defaultOn: false, hint: 'A ring spreads where the finger lands.' },
  { key: 'lift', kind: 'toggle', label: 'Lift', span: 1, defaultOn: false, hint: 'The touch grows while the finger is down.' },
  { key: 'noteThrown', kind: 'toggle', label: 'Note thrown', span: 1, defaultOn: false, hint: 'Each note\'s name thrown up off its zone.' },
  { key: 'scaleDegrees', kind: 'toggle', label: 'Degrees', span: 1, defaultOn: false, hint: 'The scale\'s degrees on its zones, the one played lit.' },
  { key: 'interval', kind: 'toggle', label: 'Interval', span: 1, defaultOn: false, hint: 'The step from the note before, as a musician writes it.' },
  { key: 'afterglow', kind: 'toggle', label: 'Afterglow', span: 1, defaultOn: false, hint: 'The zones just played glow as they fade.' },
  { key: 'pitchBubble', kind: 'toggle', label: 'Pitch bubble', span: 1, defaultOn: false, hint: 'The note on the touch, and how many cents off it while gliding.' },
  { key: 'snapPull', kind: 'toggle', label: 'Snap pull', span: 1, defaultOn: false, hint: 'The touch drawn pulling to its zone\'s centre. Not on a gliding strip.' },
  {
    key: 'demo', kind: 'select', label: 'Demo', span: 2, default: 'off', table: RIBBON_DEMOS,
    hint: 'In Preview only: a finger on the strip by itself, drawn and never sent, until a hand takes it; back a while after. Never in an exported plug-in.',
    options: RIBBON_DEMOS.map((demo) => [demo, RIBBON_DEMO_LABELS[demo]]),
  },
];

// The Chord Pad's and the Arp's motion (utils/chordArpMotion.js), drawn in Preview and the player, never sent.
export const CHORDPAD_MOTION_FIELDS = [
  { key: 'bloom', kind: 'toggle', label: 'Bloom', span: 1, defaultOn: false, hint: 'A chord\'s pad blooms out as it is held.' },
  { key: 'strumLight', kind: 'toggle', label: 'Strum light', span: 1, defaultOn: false, hint: 'Its keys on the piano strip light one by one, low to high, at the pad\'s strum.' },
  { key: 'needle', kind: 'toggle', label: 'Needle', span: 1, defaultOn: false, hint: 'A needle in the wheel\'s hub turns to the chord held. The wheel only.' },
  { key: 'voiceLines', kind: 'toggle', label: 'Voice lines', span: 1, defaultOn: false, hint: 'Lines from the chord\'s pad to each of its keys on the piano strip.' },
  { key: 'chordThrown', kind: 'toggle', label: 'Chord thrown', span: 1, defaultOn: false, hint: 'The chord\'s name thrown up off its pad.' },
  { key: 'romanThrown', kind: 'toggle', label: 'Roman thrown', span: 1, defaultOn: false, hint: 'The chord\'s numeral in the key thrown up off its pad.' },
  {
    key: 'demo', kind: 'select', label: 'Demo', span: 2, default: 'off', table: CHORD_DEMOS,
    hint: 'In Preview only: four chords played on the pads, a bar each, drawn and never sent, until a hand takes it; back a while after. Never in an exported plug-in.',
    options: CHORD_DEMOS.map((demo) => [demo, CHORD_DEMO_LABELS[demo]]),
  },
];
export const ARP_MOTION_FIELDS = [
  { key: 'glide', kind: 'toggle', label: 'Glide', span: 1, defaultOn: false, hint: 'The head slides to the next step instead of jumping.' },
  { key: 'comet', kind: 'toggle', label: 'Comet', span: 1, defaultOn: false, hint: 'The steps just played fade out behind the head.' },
  { key: 'stepPop', kind: 'toggle', label: 'Step pop', span: 1, defaultOn: false, hint: 'Each step\'s cell pops as it plays.' },
  { key: 'gateLight', kind: 'toggle', label: 'Gate light', span: 1, defaultOn: false, hint: 'The note is lit for as long as its gate holds, then let go.' },
  { key: 'noteThrown', kind: 'toggle', label: 'Note thrown', span: 1, defaultOn: false, hint: 'Each note\'s name thrown up from its step.' },
  {
    key: 'demo', kind: 'select', label: 'Demo', span: 2, default: 'off', table: ARP_DEMOS,
    hint: 'In Preview only, while it is not running: it walks its notes by itself, drawn and never sent. Never in an exported plug-in; Running plays for real.',
    options: ARP_DEMOS.map((demo) => [demo, ARP_DEMO_LABELS[demo]]),
  },
];
import { RETURN_CURVES, RETURN_MODES } from '../utils/returnToRest.js';
import {
  CHORDPAD_LAYOUTS, CROSSFADER_ORIENTATIONS, MATRIX_CELL_STYLES, METER_ORIENTATIONS, NOTERIBBON_MOD_AXES, NOTERIBBON_ORIENTATIONS, NOTERIBBON_VELOCITY_SOURCES,
  RIBBON_ORIENTATIONS, RIBBON_STYLES,
} from '../scripting/componentTables.js';
import { METER_SCALES } from '../utils/meterLayout.js';
import { METER_TEST_SIGNALS, METER_TEST_SIGNAL_LABELS } from '../utils/meterMotion.js';
import { RIBBON_MODES, RIBBON_MODE_LABELS } from '../utils/noteRibbonLayout.js';
import { WHEEL_DEMOS, WHEEL_DEMO_LABELS, WHEEL_READOUTS, WHEEL_READOUT_LABELS } from '../utils/wheelMotion.js';
import {
  CHORDPAD_MODES, CHORDPAD_VOICINGS, CHORD_TYPES, SCALES, SCALE_LABELS,
} from '../utils/chordPadLayout.js';
import { SCALE_NAMES } from '../scripting/musicTheory.js';

export const KINETIC_FIELDS = [
  { key: 'running', kind: 'toggle', label: 'Run', span: 1, defaultOn: true, hint: 'Integrate the physics in preview / player.' },
  { slot: 'sync' },
  { key: 'editable', kind: 'toggle', label: 'Fling', span: 1, defaultOn: true, hint: 'Drag the ball to throw it in preview.' },
  { slot: 'reset' },
  {
    key: 'gravity', kind: 'range', label: 'Gravity', span: 4, min: 0, max: 4, step: 0.05, default: 0, decimals: 2,
    // A script took −4..4 here, to turn gravity round, and the physics (kineticParams) plays 0..4:
    // an upward pull played as none. A script takes what is played (the Kinetic's review).
    hint: 'Downward pull. 0 = zero-g; higher makes the ball fall and settle.',
  },
  {
    key: 'restitution', kind: 'range', label: 'Bounce', span: 4, percent: true, default: 0.92,
    // A script took up to 1.5, for a wall that adds energy, and the physics keeps at most all of it
    // (kineticParams): 1.5 played as 1. A script takes what is played (the Kinetic's review).
    hint: 'Wall restitution — energy kept on each bounce. 100% = perpetual motion; lower = the ball loses energy and slows.',
  },
  {
    key: 'friction', kind: 'range', label: 'Drag', span: 4, min: 0, max: 1, step: 0.01, default: 0.04, decimals: 2,
    hint: 'Air resistance — how quickly the ball loses speed over time (0 = frictionless).',
  },
  {
    key: 'keepAlive', kind: 'range', label: 'Keep alive', span: 4, percent: true, default: 0.35,
    hint: 'When the ball nearly stalls, give it a random kick this strong to keep it moving. 0 = let it settle.',
  },
  { key: 'showTrail', kind: 'toggle', label: 'Trail', span: 1, defaultOn: true, hint: 'Comet trail behind the ball.' },
  { key: 'showWalls', kind: 'toggle', label: 'Walls', span: 1, defaultOn: true, hint: 'Draw the box walls.' },
];

// Crossfader: three of its four sections. Labels & colours stays hand-written (text inputs and the
// shared swatch cluster). The handle shapes have no table of their own; the renderer's switch on
// `handleStyle` is the only reader.
export const CROSSFADER_HANDLE_FIELDS = [
  { key: 'handleStyle', kind: 'select', label: 'Shape', span: 2, default: 'default', options: ['default', 'round', 'ring', 'blade', 'block'] },
  { key: 'trackSize', kind: 'number', label: 'Track', numberLabel: 'Width', span: 2, min: 2, max: 20, step: 1, default: 10 },
];

export const CROSSFADER_FIELDS = [
  {
    key: 'law', kind: 'select', label: 'Law', span: 2, default: 'equalPower', table: CROSSFADER_LAWS,
    hint: 'Equal-power = constant loudness. Linear = −6 dB dip at centre. Sharp = both full through the middle.',
    options: [['equalPower', 'Equal power (−3 dB)'], ['linear', 'Linear (−6 dB)'], ['sharp', 'Sharp']],
  },
  {
    key: 'orientation', kind: 'select', label: 'Orientation', span: 2, default: 'horizontal', table: CROSSFADER_ORIENTATIONS,
    hint: 'Horizontal or vertical fader.', options: [['horizontal', 'Horizontal'], ['vertical', 'Vertical']],
  },
  { key: 'mix', kind: 'number', label: 'Mix', span: 1, compact: true, min: 0, max: 1, step: 0.01, default: 0.5, clamp: true, hint: 'Position: 0 = full A, 1 = full B.' },
  { key: 'bipolar', kind: 'toggle', label: 'Bipolar', span: 1, defaultOn: false, hint: 'Mix port emits −1..1.' },
  { key: 'editable', kind: 'toggle', label: 'Editable', span: 1, defaultOn: true, hint: 'Drag the handle in preview.' },
  {
    key: 'detent', kind: 'number', label: 'Detent', span: 1, compact: true, min: 0, max: 0.5, step: 0.01, default: 0.03, clamp: true,
    hint: 'Snap-to-centre threshold (0 = off).',
    script: { min: 0, max: 1 },   // the script verb has always taken the whole 0..1
  },
  { key: 'showGains', kind: 'toggle', label: 'Gain bars', span: 1, defaultOn: false, hint: 'Draw per-side gain indicators.' },
];

const springing = (values) => String(values.returnMode ?? 'none') !== 'none';

// Its motion (utils/crossfaderMotion.js), drawn in Preview and the player, never sent.
export const CROSSFADER_MOTION_FIELDS = [
  { key: 'lift', kind: 'toggle', label: 'Lift', span: 1, defaultOn: false, hint: 'The handle grows a little while it is held.' },
  { key: 'detentSnap', kind: 'toggle', label: 'Snap', span: 1, defaultOn: false, hint: 'A tick of light as it passes the centre detent.' },
  { key: 'settle', kind: 'toggle', label: 'Settle', span: 1, defaultOn: false, hint: 'The handle shudders as it springs back to rest.' },
  { key: 'scratchTrail', kind: 'toggle', label: 'Trail', span: 1, defaultOn: false, hint: 'Ghosts of the handle where it just was.' },
  { key: 'sideGlow', kind: 'toggle', label: 'Side glow', span: 1, defaultOn: false, hint: 'Each end lit by how much of its side is heard.' },
  { key: 'blendWash', kind: 'toggle', label: 'Wash', span: 1, defaultOn: false, hint: 'The two sides\' colours across the fader, as they mix.' },
  { key: 'cutFlash', kind: 'toggle', label: 'Cut flash', span: 1, defaultOn: false, hint: 'A flash at an end as the handle reaches it.' },
  { key: 'sideThrown', kind: 'toggle', label: 'Throw', span: 1, defaultOn: false, hint: 'A side\'s name thrown up as the handle reaches its end.' },
  {
    key: 'readout', kind: 'select', label: 'Readout', span: 2, default: 'off', table: XFADE_READOUTS,
    hint: 'The blend between the two names: how much of each out of a hundred, or each side\'s gain under the curve.',
    options: XFADE_READOUTS.map((unit) => [unit, XFADE_READOUT_LABELS[unit]]),
  },
  {
    key: 'demo', kind: 'select', label: 'Demo', span: 2, default: 'off', table: XFADE_DEMOS,
    hint: 'In Preview only: the handle moves by itself, drawn and never sent, until a hand takes it; back after a pause when the hand lets go. Never in an exported plug-in.',
    options: XFADE_DEMOS.map((demo) => [demo, XFADE_DEMO_LABELS[demo]]),
  },
];

// The Curve Display's motion (utils/curveMotion.js), drawn in Preview and the player, never sent. What
// only one mode can show is offered in that mode.
const curveIs = (mode) => (values) => String(values.mode ?? 'filter') === mode;
export const CURVE_MOTION_FIELDS = [
  { key: 'drawOn', kind: 'toggle', label: 'Draw on', span: 1, defaultOn: false, hint: 'The curve drawn on, left to right, as the panel opens.' },
  { key: 'ghost', kind: 'toggle', label: 'Ghost', span: 1, defaultOn: false, hint: 'When its shape changes (a type, a slope, a waveform), the old shape stays faintly, then fades.' },
  { key: 'lineGlow', kind: 'toggle', label: 'Line glow', span: 1, defaultOn: false, hint: 'The line lit while the curve is changing.' },
  {
    key: 'morphMs', kind: 'number', label: 'Morph (ms)', span: 1, compact: true, min: 0, max: MORPH_MAX_MS, step: 10, default: 0, clamp: true,
    hint: 'How long a new shape (a type, a slope, a waveform) is eased into. 0 jumps to it.',
  },
  { key: 'growHand', kind: 'toggle', label: 'Grow', span: 1, defaultOn: false, hint: 'The dot grows under the pointer, and more while it is held.' },
  { key: 'touchRipple', kind: 'toggle', label: 'Ripple', span: 1, defaultOn: false, hint: 'A ring spreads from a dot as it is taken.' },
  { key: 'dragGuides', kind: 'toggle', label: 'Guides', span: 1, defaultOn: false, hint: 'Lines from the dot in hand to both axes.' },
  { key: 'dragReadout', kind: 'toggle', label: 'Drag readout', span: 1, defaultOn: false, hint: 'Where the dot in hand is, beside it as it moves.' },
  { key: 'peakGlow', kind: 'toggle', label: 'Peak glow', span: 1, defaultOn: false, when: curveIs('filter'), hint: 'The resonance peak lit by how tall it stands.' },
  { key: 'cutoffLine', kind: 'toggle', label: 'Cutoff line', span: 1, defaultOn: false, when: curveIs('filter'), hint: 'A line down from the cutoff, its hertz at the foot.' },
  { key: 'stopBand', kind: 'toggle', label: 'Stop band', span: 1, defaultOn: false, when: curveIs('filter'), hint: 'The part the filter cuts away is shaded.' },
  { key: 'bandLit', kind: 'toggle', label: 'Band lit', span: 1, defaultOn: false, when: curveIs('eq'), hint: 'The band in hand drawn as its own bell under the curve.' },
  { key: 'gainThrown', kind: 'toggle', label: 'Gain thrown', span: 1, defaultOn: false, when: curveIs('eq'), hint: 'A band\'s gain in dB thrown up from its dot as it is let go.' },
  { key: 'flatTick', kind: 'toggle', label: 'Flat tick', span: 1, defaultOn: false, when: curveIs('eq'), hint: 'A tick of light on the 0 dB line as a band crosses flat.' },
  { key: 'waveScroll', kind: 'toggle', label: 'Scroll', span: 1, defaultOn: false, when: curveIs('wave'), hint: 'The waveform runs through the display.' },
  { key: 'scanDot', kind: 'toggle', label: 'Scan dot', span: 1, defaultOn: false, when: curveIs('wave'), hint: 'A dot rides along the wave.' },
  { key: 'levelBreath', kind: 'toggle', label: 'Level breath', span: 1, defaultOn: false, when: curveIs('wave'), hint: 'The shading swells as the level changes.' },
  {
    key: 'demo', kind: 'select', label: 'Demo', span: 2, default: 'off', table: CURVE_DEMOS,
    hint: 'In Preview only: what it draws moved by itself, never sent and moving no control it follows, until a hand takes a dot; back a while after. Each Demo moves one mode. Never in an exported plug-in.',
    options: CURVE_DEMOS.map((demo) => [demo, CURVE_DEMO_LABELS[demo]]),
  },
];

export const CROSSFADER_RETURN_FIELDS = [
  {
    key: 'returnMode', kind: 'select', label: 'On release', span: 2, default: 'none', table: RETURN_MODES,
    hint: 'Where the handle goes when you let go. Shared with the ribbon and the joystick, so an end is reachable now and not only the centre.',
    options: [['none', 'Latch (stay put)'], ['center', 'Centre'], ['min', 'Minimum'], ['max', 'Maximum'], ['rest', 'A set value']],
  },
  {
    key: 'returnValue', kind: 'number', label: 'Rest', span: 1, compact: true, min: 0, max: 1, step: 0.01, default: 0.5, clamp: true,
    hint: 'Mix to return to (0 = A, 1 = B).', when: (values) => values.returnMode === 'rest',
  },
  { key: 'returnTime', kind: 'number', label: 'Time (ms)', bare: true, min: 0, max: 5000, step: 10, default: 250, clamp: 'min', reset: false, when: springing },
  {
    key: 'returnCurve', kind: 'select', label: 'Curve', span: 2, default: 'linear', table: RETURN_CURVES, when: springing,
    hint: 'Linear is the constant-speed walk these controls always had. Exp covers most of the distance early, which is what a real spring does.',
    options: [['linear', 'Linear'], ['exp', 'Spring (exp)'], ['ease', 'Ease']],
  },
];

// Ribbon: the ordinary fields of all three sections. The preset buttons are the editor's own slot;
// the Label text and the colour swatches stay hand-written after the Display toggles.
export const RIBBON_FIELDS = [
  { slot: 'presets' },
  {
    key: 'style', kind: 'select', label: 'Style', span: 2, default: 'ribbon', table: RIBBON_STYLES,
    hint: 'Flat touch strip or a 3-D wheel.',
    options: [['ribbon', 'Ribbon (strip)'], ['wheel', 'Wheel (flat)'], ['wheel3d', 'Wheel (realistic)']],
  },
  {
    key: 'orientation', kind: 'select', label: 'Orientation', span: 2, default: 'vertical', table: RIBBON_ORIENTATIONS,
    hint: 'Vertical or horizontal.', options: [['vertical', 'Vertical'], ['horizontal', 'Horizontal']],
  },
  { key: 'value', kind: 'number', label: 'Value', numberLabel: 'Val', span: 1, compact: true, min: 0, max: 1, step: 0.01, default: 0.5, clamp: true, hint: 'Current / rest position (0–1).' },
  { key: 'bipolar', kind: 'toggle', label: 'Bipolar', span: 1, defaultOn: false, hint: 'Value port emits −1..1 (pitch bend).' },
  { key: 'editable', kind: 'toggle', label: 'Editable', span: 1, defaultOn: true, hint: 'Touch/drag in preview.' },
];

export const RIBBON_RETURN_FIELDS = [
  {
    key: 'returnMode', kind: 'select', label: 'Mode', span: 2, default: 'none', table: RETURN_MODES,
    hint: 'What the value does on release. Centre = pitch wheel; None = latch (mod wheel / ribbon).',
    options: [['none', 'None (latch)'], ['center', 'Centre'], ['min', 'Min'], ['max', 'Max'], ['rest', 'Rest value']],
  },
  {
    key: 'returnValue', kind: 'number', label: 'Rest', span: 1, compact: true, min: 0, max: 1, step: 0.01, default: 0.5, clamp: true,
    hint: 'Rest value (0–1).', when: (values) => values.returnMode === 'rest',
  },
  { key: 'returnTime', kind: 'number', label: 'Time (ms)', bare: true, min: 0, max: 5000, step: 10, default: 125, clamp: 'min', reset: false, when: springing },
  {
    key: 'returnCurve', kind: 'select', label: 'Curve', span: 2, default: 'linear', table: RETURN_CURVES, when: springing,
    hint: 'Linear is the constant-speed walk these controls always had. Exp covers most of the distance early, which is what a real spring does.',
    options: [['linear', 'Linear'], ['exp', 'Spring (exp)'], ['ease', 'Ease']],
  },
  { key: 'snap', kind: 'number', label: 'Snap', span: 1, compact: true, min: 0, max: 1, step: 0.01, default: 0, clamp: true, hint: 'Value snap step (0 = continuous).' },
];

export const RIBBON_DISPLAY_FIELDS = [
  { key: 'showGlow', kind: 'toggle', label: 'Touch glow', span: 1, defaultOn: true, hint: 'Glow while held.' },
  { key: 'valuePrecision', kind: 'number', label: 'Precision', numberLabel: 'Prec', span: 1, compact: true, min: 0, max: 6, default: 2, round: true, clamp: 'min', hint: 'Decimal places a Label showing its value prints.' },
  {
    key: 'readoutUnit', kind: 'select', label: 'Readout in', span: 2, default: 'plain', table: WHEEL_READOUTS,
    hint: 'What a Label showing its value prints, and the value it throws. As set: the value, −1..1 when bipolar. Semitones: the bend over the bend range. MIDI value: 0–127, or a bend of ±8192.',
    options: WHEEL_READOUTS.map((unit) => [unit, WHEEL_READOUT_LABELS[unit]]),
  },
  { key: 'bendRange', kind: 'number', label: 'Bend range', numberLabel: 'Range', span: 1, compact: true, min: 1, max: 48, step: 1, default: 2, clamp: true, hint: 'Semitones either way, for the semitone readout and the ticks.' },
];

// Motion (utils/wheelMotion.js; the Components showcase's pitch and mod wheels): drawn in Preview and
// the player only, never sent. The rail, lamp, LEDs, arc and ticks sit in the pads beside the wheel.
export const RIBBON_MOTION_FIELDS = [
  { key: 'rollRidges', kind: 'toggle', label: 'Ridges', span: 1, defaultOn: false, hint: 'The wheel\'s surface turns as it moves (a flat wheel; the realistic one already does).' },
  { key: 'settle', kind: 'toggle', label: 'Settle', span: 1, defaultOn: false, hint: 'A sprung wheel shudders as it snaps back to rest.' },
  { key: 'lift', kind: 'toggle', label: 'Lift', span: 1, defaultOn: false, hint: 'The wheel rises a little while it is held.' },
  { key: 'detentTick', kind: 'toggle', label: 'Detent', span: 1, defaultOn: false, hint: 'A tick of light as it passes its rest.' },
  { key: 'bendLight', kind: 'toggle', label: 'Bend light', span: 1, defaultOn: false, hint: 'It lights the further it is moved from rest.' },
  { key: 'fillRail', kind: 'toggle', label: 'Rail', span: 1, defaultOn: false, hint: 'A light in the slot beside it, filled to the value.' },
  { key: 'centreLamp', kind: 'toggle', label: 'Rest lamp', span: 1, defaultOn: false, hint: 'A lamp at its rest, lit while it rests there.' },
  { key: 'ledLadder', kind: 'toggle', label: 'LEDs', span: 1, defaultOn: false, hint: 'A column of LEDs lit to the value.' },
  { key: 'throwValues', kind: 'toggle', label: 'Throw', span: 1, defaultOn: false, hint: 'The value thrown up from the wheel as the hand lets go.' },
  { key: 'bendArc', kind: 'toggle', label: 'Arc', span: 1, defaultOn: false, hint: 'An arc beside it from rest to where it is.' },
  { key: 'echo', kind: 'toggle', label: 'Echo', span: 1, defaultOn: false, hint: 'Ghosts of the notch where it just was.' },
  { key: 'ticks', kind: 'toggle', label: 'Ticks', span: 1, defaultOn: false, hint: 'Marks along the slot, a semitone apart (eighths when not bipolar), the nearest lit.' },
  { key: 'touchRings', kind: 'toggle', label: 'Touch rings', span: 1, defaultOn: false, hint: 'A strip\'s own: rings spreading from where a finger lands.' },
  { key: 'fingerTrail', kind: 'toggle', label: 'Trail', span: 1, defaultOn: false, hint: 'A strip\'s own: the finger\'s trail as it slides, fading.' },
  { key: 'touchGlow', kind: 'toggle', label: 'Glow', span: 1, defaultOn: false, hint: 'A strip\'s own: a glow under the finger while it touches.' },
  {
    key: 'demo', kind: 'select', label: 'Demo', span: 2, default: 'off', table: WHEEL_DEMOS,
    hint: 'In Preview only: it moves by itself, drawn and never sent, until a hand takes it; back after a pause when the hand lets go. Never in an exported plug-in.',
    options: WHEEL_DEMOS.map((demo) => [demo, WHEEL_DEMO_LABELS[demo]]),
  },
];

// Note Ribbon. The key picker (its note names follow the scale's sharps or flats, and it stores a
// number), the shared panel-key cell, the range preview, the bend note, the echo swatch and the
// MIDI summary are the editor's own slots. The whole numbers read and write as the editor always
// did: a stored "60" shows 60, junk shows the default, and a write is rounded and clamped.
export const NOTERIBBON_KEYBOARD_FIELDS = [
  {
    key: 'mode', kind: 'select', label: 'Mode', span: 2, default: 'snap', table: RIBBON_MODES,
    hint: 'Scale snap = in-key notes only. Chromatic = every semitone. Glide = continuous pitch via pitch bend.',
    options: RIBBON_MODES.map((mode) => [mode, RIBBON_MODE_LABELS[mode] ?? mode]),
  },
  {
    key: 'orientation', kind: 'select', label: 'Orientation', span: 2, default: 'horizontal', table: NOTERIBBON_ORIENTATIONS,
    hint: 'Vertical strips run low-at-the-bottom.', options: [['horizontal', 'Horizontal'], ['vertical', 'Vertical']],
  },
  { slot: 'panelKey' },
  { slot: 'key' },
  {
    key: 'scale', kind: 'select', label: 'Scale', span: 1, default: 'major', table: SCALE_NAMES,
    hint: 'Which notes count as in key.', options: Object.keys(SCALES).map((scale) => [scale, SCALE_LABELS[scale] ?? scale]),
  },
  { key: 'baseNote', kind: 'number', integer: true, label: 'Lowest', numberLabel: 'Note', span: 1, compact: true, min: 0, max: 127, step: 1, default: 48, reset: false, hint: 'MIDI note at the low end of the strip (48 = C3, 60 = middle C).' },
  { key: 'octaves', kind: 'number', integer: true, label: 'Octaves', numberLabel: 'Oct', span: 1, compact: true, min: 1, max: 5, step: 1, default: 2, reset: false, hint: 'How far the strip reaches. Wider = more range, narrower = more precision per pixel.' },
  { slot: 'span' },
];

const glide = (values) => String(values.mode ?? 'snap') === 'glide';

export const NOTERIBBON_PERFORMANCE_FIELDS = [
  { key: 'bendRange', kind: 'number', integer: true, label: 'Bend range', numberLabel: 'Bend', span: 1, compact: true, min: 1, max: 48, step: 1, default: 2, reset: false, when: glide, hint: 'Semitones of pitch bend. Must match the synth\'s own bend range; 2 is the common default.' },
  { slot: 'bendNote', when: glide },
  { key: 'velocity', kind: 'number', integer: true, label: 'Velocity', numberLabel: 'Vel', span: 1, compact: true, min: 1, max: 127, step: 1, default: 96, reset: false, hint: 'Note-on velocity (1–127) when velocity is fixed.' },
  {
    key: 'velocityFrom', kind: 'select', label: 'Vel. from', span: 1, default: 'fixed', table: NOTERIBBON_VELOCITY_SOURCES,
    hint: 'Position takes velocity from where on the short axis you touched — the closest a mouse gets to dynamics.',
    options: [['fixed', 'Fixed'], ['position', 'Touch position']],
  },
  { key: 'channel', kind: 'number', integer: true, label: 'Channel', numberLabel: 'Ch', span: 1, compact: true, min: 1, max: 16, step: 1, default: 1, reset: false, hint: 'MIDI channel for notes, bend and the CC (1–16).' },
  { key: 'latch', kind: 'toggle', label: 'Latch', span: 1, defaultOn: false, hint: 'The note keeps sounding after release; touch again to silence it.' },
  {
    key: 'modAxis', kind: 'select', label: 'Cross axis', span: 2, default: 'none', table: NOTERIBBON_MOD_AXES,
    hint: 'The short axis as a second expression dimension — standing in for the pressure a real ribbon senses.',
    options: [['none', 'Off'], ['cc', 'Send a CC']],
  },
  { key: 'modCc', kind: 'number', integer: true, label: 'CC', span: 1, compact: true, min: 0, max: 127, step: 1, default: 1, reset: false, when: (values) => String(values.modAxis ?? 'none') === 'cc', hint: 'Which controller that axis sends (1 = mod wheel, 74 = filter cutoff on many synths).' },
  { key: 'echo', kind: 'toggle', label: 'Echo MIDI in', span: 1, defaultOn: false, hint: 'Outline the matching zones from notes arriving on the hardware MIDI input.' },
  { key: 'echoChannel', kind: 'number', integer: true, label: 'In channel', numberLabel: 'Ch', span: 1, compact: true, min: 0, max: 16, step: 1, default: 0, reset: false, when: (values) => values.echo === true, hint: 'Which MIDI channel to watch. 0 = omni (any channel), which is usually what you want.' },
  { slot: 'echoColour', when: (values) => values.echo === true },
  { key: 'editable', kind: 'toggle', label: 'Playable', span: 1, defaultOn: true, hint: 'Allow playing the strip in preview / the player.' },
  { slot: 'info' },
];

export const NOTERIBBON_APPEARANCE_FIELDS = [
  { key: 'showHeader', kind: 'toggle', label: 'Header', span: 1, defaultOn: true, hint: 'Show the key / mode / current-note strip.' },
  { key: 'showNames', kind: 'toggle', label: 'Note names', span: 1, defaultOn: true, hint: 'Print note names on the zones (hidden automatically when they\'re too narrow).' },
];

// Chord Pad. The key picker, the panel-key cell, the pad preview, the echo swatch and the MIDI note
// are the editor's own slots. Octave and Octaves are the ranges chordPadLayout.js clamps to; a script
// used to be offered −4..4 and 1..8 and had the ends clamped away. Columns and Strum are not clamped
// by the component above their minimum, and a script keeps the wider reach it always had.
const chords = (values) => String(values.mode ?? 'chords') === 'chords';

export const CHORDPAD_FIELDS = [
  {
    key: 'layout', kind: 'select', label: 'Layout', span: 2, default: 'wheel', table: CHORDPAD_LAYOUTS,
    hint: 'Wheel = circle of fifths, with relative minors inside their majors. Grid = compact, in-key only.',
    options: [['wheel', 'Wheel (circle of fifths)'], ['grid', 'Grid']],
  },
  {
    key: 'mode', kind: 'select', label: 'Mode', span: 2, default: 'chords', table: CHORDPAD_MODES,
    hint: 'Chords = one chord per pad. Notes = one scale note per pad (isomorphic).', options: [['chords', 'Chords'], ['notes', 'Notes']],
  },
  { slot: 'panelKey' },
  { slot: 'key' },
  {
    key: 'scale', kind: 'select', label: 'Scale', span: 2, default: 'major', table: SCALE_NAMES,
    hint: 'Determines which chords are in key.', options: Object.keys(SCALES).map((scale) => [scale, SCALE_LABELS[scale] ?? scale]),
  },
  {
    key: 'chordType', kind: 'select', label: 'Chords', span: 2, default: 'triad', table: CHORD_TYPES, when: chords,
    hint: 'Triads or four-note sevenths.', options: [['triad', 'Triads'], ['seventh', 'Sevenths']],
  },
  {
    key: 'voicing', kind: 'select', label: 'Voicing', span: 1, default: 'close', table: CHORDPAD_VOICINGS, when: chords,
    hint: 'Close = tight stack. Spread = alternate notes up an octave. Drop-2 = the 2nd-from-top drops an octave.',
    options: [['close', 'Close'], ['spread', 'Spread'], ['drop2', 'Drop 2']],
  },
  { key: 'inversion', kind: 'number', integer: true, label: 'Inversion', numberLabel: 'Inv', span: 1, compact: true, min: 0, max: 3, step: 1, default: 0, when: chords, hint: 'Rotate the chord tones upward.' },
  { key: 'noteSpan', kind: 'number', integer: true, label: 'Octaves', numberLabel: 'Oct', span: 1, compact: true, min: 1, max: 3, step: 1, default: 2, when: (values) => !chords(values), hint: 'How many octaves of scale notes to lay out.' },
  {
    key: 'gridCols', kind: 'number', integer: true, label: 'Columns', numberLabel: 'Cols', span: 1, compact: true, min: 1, max: 8, step: 1, default: 4,
    script: { min: 1, max: 12 }, when: (values) => String(values.layout ?? 'wheel') === 'grid', hint: 'Grid width.',
  },
  { slot: 'preview' },
];

export const CHORDPAD_PERFORMANCE_FIELDS = [
  { key: 'octave', kind: 'number', integer: true, label: 'Octave', numberLabel: 'Oct', span: 1, compact: true, min: -3, max: 3, step: 1, default: 0, hint: 'Transpose the whole pad in octaves.' },
  { key: 'velocity', kind: 'number', integer: true, label: 'Velocity', numberLabel: 'Vel', span: 1, compact: true, min: 1, max: 127, step: 1, default: 96, hint: 'Note-on velocity (1–127).' },
  { key: 'channel', kind: 'number', integer: true, label: 'Channel', numberLabel: 'Ch', span: 1, compact: true, min: 1, max: 16, step: 1, default: 1, hint: 'MIDI channel the notes go out on (1–16).' },
  {
    key: 'strumMs', kind: 'number', integer: true, label: 'Strum', span: 1, compact: true, min: 0, max: 200, step: 2, default: 0,
    script: { min: 0, max: 2000 }, hint: 'Milliseconds between chord notes (0 = block chord).',
  },
  { key: 'latch', kind: 'toggle', label: 'Latch', span: 1, defaultOn: false, hint: 'Pads keep sounding until tapped again (hands-free auditioning).' },
  { key: 'editable', kind: 'toggle', label: 'Playable', span: 1, defaultOn: true, hint: 'Allow playing the pads in preview / the player.' },
  { key: 'showPiano', kind: 'toggle', label: 'Piano', span: 1, defaultOn: true, hint: 'Show the sounding-notes keyboard strip.' },
  { key: 'showRomans', kind: 'toggle', label: 'Numerals', span: 1, defaultOn: true, hint: 'Show roman numerals (I, ii, ♭VII…) on the pads.' },
  { key: 'echo', kind: 'toggle', label: 'Echo MIDI in', span: 1, defaultOn: false, hint: 'Outline the pads and piano strip from notes arriving on the hardware MIDI input.' },
  { key: 'echoChannel', kind: 'number', integer: true, label: 'In channel', numberLabel: 'Ch', span: 1, compact: true, min: 0, max: 16, step: 1, default: 0, when: (values) => values.echo === true, hint: 'Which MIDI channel to watch. 0 = omni (any channel), which is usually what you want.' },
  { slot: 'echoColour', when: (values) => values.echo === true },
  { slot: 'note' },
];

// Meter. Most of its numbers have no range in the inspector — a dB floor, a value in the meter's own
// units, an arc angle — so they stay unclamped here as they were, and the script verbs over them keep
// their own limits. The value source (a list of the panel's controls), the swatches and the text
// inputs are the editor's own slots; the Zones list and the Peak hold header switch stay hand-written.
export const METER_FIELDS = [
  {
    key: 'orientation', kind: 'select', label: 'Orientation', span: 2, default: 'horizontal', table: METER_ORIENTATIONS,
    hint: 'Horizontal / vertical bar, or a radial arc.', options: [['horizontal', 'Horizontal'], ['vertical', 'Vertical'], ['arc', 'Arc']],
  },
  {
    key: 'scale', kind: 'select', label: 'Scale', span: 2, default: 'linear', table: METER_SCALES,
    hint: 'Linear, or decibel (0 dB near full scale).', options: [['linear', 'Linear'], ['db', 'Decibel']],
  },
  { key: 'dbFloor', kind: 'number', label: 'dB floor', numberLabel: 'Floor', span: 1, compact: true, default: -60, when: (values) => String(values.scale) === 'db', hint: 'Decibels at the bottom of the meter.' },
  { key: 'dbCeil', kind: 'number', label: 'dB ceil', numberLabel: 'Ceil', span: 1, compact: true, default: 6, when: (values) => String(values.scale) === 'db', hint: 'Decibels at the top of the meter.' },
];

export const METER_VALUE_FIELDS = [
  { slot: 'source' },
  { key: 'value', kind: 'number', label: 'Value', numberLabel: 'Val', span: 1, compact: true, default: 0, when: (values) => !values.valueSourceId, hint: 'Static/test value shown when nothing drives the meter.' },
  { key: 'valueMin', kind: 'number', label: 'Min', span: 1, compact: true, default: 0, hint: 'Value at empty.' },
  { key: 'valueMax', kind: 'number', label: 'Max', span: 1, compact: true, default: 1, hint: 'Value at full.' },
];

export const METER_FILL_FIELDS = [
  { key: 'segments', kind: 'number', label: 'Segments', numberLabel: 'Seg', span: 1, compact: true, min: 0, max: 64, default: 0, round: true, clamp: 'min', hint: '0 = smooth continuous fill; N = N discrete LED segments.' },
  { key: 'gradient', kind: 'toggle', label: 'Gradient', span: 1, defaultOn: true, hint: 'Blend zone colours smoothly vs hard steps.' },
  { key: 'rounded', kind: 'number', label: 'Rounded', numberLabel: 'Rad', span: 1, compact: true, min: 0, default: 3, clamp: 'min', hint: 'Fill corner radius (px).' },
  { key: 'thickness', kind: 'number', label: 'Thickness', numberLabel: 'Thick', span: 1, compact: true, min: 0, default: 0, clamp: 'min', hint: 'Bar/arc thickness in px (0 = fill the box).' },
  { slot: 'track' },
];

const peakHold = (values) => values.peakHold === true;

export const METER_PEAK_FIELDS = [
  { key: 'peakHoldMs', kind: 'number', label: 'Hold (ms)', numberLabel: 'Hold', span: 1, compact: true, min: 0, default: 1200, clamp: 'min', when: peakHold, hint: 'How long the marker holds before falling.' },
  { key: 'peakDecayPerSec', kind: 'number', label: 'Decay/s', numberLabel: 'Decay', span: 1, compact: true, min: 0, step: 0.05, default: 0.4, clamp: 'min', when: peakHold, hint: 'Normalized units per second the marker falls.' },
  { slot: 'peakColour', when: peakHold },
];

// What moves a meter by itself (utils/meterMotion.js): a needle's ballistics, as drawn, and a test
// signal so it moves in Preview with nothing connected.
export const METER_MOTION_FIELDS = [
  { key: 'riseTime', kind: 'number', label: 'Rise (ms)', numberLabel: 'Rise', span: 1, compact: true, min: 0, max: 5000, step: 10, default: 0, round: true, clamp: 'min', hint: 'How long the drawing takes to rise to a new level. 0 with Fall 0: it jumps. Its reading does not wait.' },
  { key: 'fallTime', kind: 'number', label: 'Fall (ms)', numberLabel: 'Fall', span: 1, compact: true, min: 0, max: 5000, step: 10, default: 0, round: true, clamp: 'min', hint: 'How long the drawing takes to fall back. A PPM falls slowly.' },
  { key: 'overshoot', kind: 'number', label: 'Overshoot', numberLabel: 'Over', span: 1, compact: true, min: 0, max: 0.5, step: 0.01, default: 0, clamp: 'min', hint: 'How far past a new level the needle swings first, as a share of the move (a VU about 0.015).' },
  {
    key: 'testSignal', kind: 'select', label: 'Test signal', span: 2, default: '', table: METER_TEST_SIGNALS,
    hint: 'Moves the meter in Preview while nothing drives it. Never in an exported plug-in.',
    options: METER_TEST_SIGNALS.map((value) => [value, METER_TEST_SIGNAL_LABELS[value]]),
  },
];

// A meter's reading and caption are Labels of their own (utils/labelShows.js; its Labels section):
// what is left here is how a Label showing its reading prints it.
export const METER_READOUT_FIELDS = [
  { key: 'showTicks', kind: 'toggle', label: 'Ticks', span: 1, defaultOn: false, hint: 'Draw scale tick marks along the meter.' },
  { key: 'tickCount', kind: 'number', label: 'Tick count', numberLabel: 'Ticks', span: 1, compact: true, min: 1, max: 20, default: 4, round: true, clamp: 'min', when: (values) => values.showTicks === true, hint: 'Number of divisions (marks = count + 1).' },
  { key: 'valuePrecision', kind: 'number', label: 'Precision', numberLabel: 'Prec', span: 1, compact: true, min: 0, max: 6, default: 0, round: true, clamp: 'min', hint: 'Decimal places a Label showing the reading prints.' },
  { slot: 'suffix' },
];

export const METER_ARC_FIELDS = [
  { key: 'arcStart', kind: 'number', label: 'Start°', numberLabel: 'Start', span: 1, compact: true, default: 135, hint: 'Arc start angle (clockwise from 3 o\'clock).' },
  { key: 'arcSweep', kind: 'number', label: 'Sweep°', numberLabel: 'Sweep', span: 1, compact: true, default: 270, hint: 'Degrees the arc sweeps.' },
];

// Mod Matrix. The Clear button is the editor's slot; the source and destination lists and the amounts
// grid stay hand-written. Snap is a step in amount units (0.25 snaps cells to quarters), which the
// script verb used to take as a whole number 0..64 — so a script could set no step but 0 or 1.
export const MATRIX_FIELDS = [
  {
    key: 'cellStyle', kind: 'select', label: 'Cell style', span: 2, default: 'bar', table: MATRIX_CELL_STYLES,
    hint: 'How each cell shows its amount.', options: [['bar', 'Bar'], ['fill', 'Fill'], ['dot', 'Dot']],
  },
  { key: 'bipolar', kind: 'toggle', label: 'Bipolar', span: 1, defaultOn: true, hint: 'Amounts range −1..1 (vs 0..1).' },
  { key: 'editable', kind: 'toggle', label: 'Editable', span: 1, defaultOn: true, hint: 'Drag cells in preview.' },
  { key: 'showLabels', kind: 'toggle', label: 'Labels', span: 1, defaultOn: true, hint: 'Show source/destination labels.' },
  { key: 'showValues', kind: 'toggle', label: 'Values', span: 1, defaultOn: false, hint: 'Print the amount in each cell.' },
  { key: 'step', kind: 'number', label: 'Snap', span: 1, compact: true, min: 0, max: 1, step: 0.05, default: 0, clamp: true, hint: 'Cell amount snap step (0 = free).' },
  { slot: 'clear' },
];

/** Every field set, by the model section it edits. */
export const FIELD_SETS = {
  Kinetic: [...KINETIC_FIELDS, ...KINETIC_MOTION_FIELDS],
  Crossfader: [...CROSSFADER_HANDLE_FIELDS, ...CROSSFADER_FIELDS, ...CROSSFADER_RETURN_FIELDS, ...CROSSFADER_MOTION_FIELDS],
  Curve: CURVE_MOTION_FIELDS,
  Ribbon: [...RIBBON_FIELDS, ...RIBBON_RETURN_FIELDS, ...RIBBON_DISPLAY_FIELDS, ...RIBBON_MOTION_FIELDS],
  NoteRibbon: [...NOTERIBBON_KEYBOARD_FIELDS, ...NOTERIBBON_PERFORMANCE_FIELDS, ...NOTERIBBON_APPEARANCE_FIELDS, ...NOTERIBBON_MOTION_FIELDS],
  ChordPad: [...CHORDPAD_FIELDS, ...CHORDPAD_PERFORMANCE_FIELDS, ...CHORDPAD_MOTION_FIELDS],
  Arp: ARP_MOTION_FIELDS,
  Transport: TRANSPORT_MOTION_FIELDS,
  Looper: LOOPER_MOTION_FIELDS,
  Macro: MACRO_MOTION_FIELDS,
  Turing: TURING_MOTION_FIELDS,
  Recorder: RECORDER_MOTION_FIELDS,
  Orbit: ORBIT_MOTION_FIELDS,
  Constellation: CONSTELLATION_MOTION_FIELDS,
  Timbre: TIMBRE_MOTION_FIELDS,
  Router: ROUTER_MOTION_FIELDS,
  Phrase: PHRASE_MOTION_FIELDS,
  Setlist: SETLIST_MOTION_FIELDS,
  Harmoniser: HARMONISER_MOTION_FIELDS,
  SplitZone: SPLIT_ZONE_MOTION_FIELDS,
  Constraint: CONSTRAINT_MOTION_FIELDS,
  Numpad: NUMPAD_MOTION_FIELDS,
  Panic: PANIC_MOTION_FIELDS,
  Label: LABEL_MOTION_FIELDS,
  Combobox: COMBOBOX_MOTION_FIELDS,
  Listbox: LISTBOX_MOTION_FIELDS,
  TextInput: TEXT_INPUT_MOTION_FIELDS,
  Spinner: SPINNER_MOTION_FIELDS,
  Progress: PROGRESS_MOTION_FIELDS,
  Shape: SHAPE_MOTION_FIELDS,
  TabContainer: TAB_MOTION_FIELDS,
  ScrollArea: SCROLL_MOTION_FIELDS,
  Image: IMAGE_MOTION_FIELDS,
  Frame: FRAME_MOTION_FIELDS,
  Joystick: JOYSTICK_MOTION_FIELDS,
  Envelope: ENVELOPE_MOTION_FIELDS,
  StepSequencer: STEP_SEQUENCER_MOTION_FIELDS,
  DrumPads: DRUM_PAD_MOTION_FIELDS,
  Matrix: [...MATRIX_FIELDS, ...MATRIX_MOTION_FIELDS],
  Meter: [...METER_FIELDS, ...METER_VALUE_FIELDS, ...METER_FILL_FIELDS, ...METER_PEAK_FIELDS, ...METER_MOTION_FIELDS, ...METER_READOUT_FIELDS, ...METER_ARC_FIELDS],
};
