// showcaseCollections.js — the showcase collections, each a folder of demo panels under CE/panels/
// generated from its script: the Film Festival, the Song Book, Mechanisms, the Gallery, the
// Animated Synths, the Showpieces and Components (a folder a component, under Components/). Where
// each goes and exactly what each file holds; export-showcases.mjs writes them, and the tests hold
// the committed files to this.
import { join } from 'node:path';
import { FILMS } from './filmFestivalPanels.js';
import { SONGS } from './songBookPanels.js';
import { MECHANISMS } from './mechanismsPanels.js';
import { GALLERY } from './galleryPanels.js';
import { SYNTHS } from './synthPanels.js';
import { SHOWPIECES } from './showpiecePanels.js';
import { KNOB_PANELS, SLIDER_PANELS, BUTTON_PANELS, CHOICE_PANELS, METER_PANELS, LCD_PANELS, KEYBOARD_PANELS, PIXEL_PANELS, ENVELOPE_PANELS, JOYSTICK_PANELS, STEP_SEQUENCER_PANELS, WHEEL_PANELS, DRUM_PAD_PANELS, CROSSFADER_PANELS, CHORD_ARP_PANELS, NOTE_RIBBON_PANELS, TRANSPORT_PANELS, MATRIX_PANELS, LOOPER_PANELS, MACRO_PANELS, TURING_PANELS, RECORDER_PANELS, ORBIT_PANELS, KINETIC_PANELS, CONSTELLATION_PANELS, TIMBRE_PANELS, ROUTER_PANELS, PHRASE_PANELS, SETLIST_PANELS, HARMONISER_PANELS, SPLIT_ZONE_PANELS, CONSTRAINT_PANELS, NUMPAD_PANELS, PANIC_PANELS, STRIP_PANELS, LABEL_PANELS, COMBOBOX_PANELS, LISTBOX_PANELS, TEXT_INPUT_PANELS, NUMBER_PANELS, RANGE_PANELS, PROGRESS_PANELS, SHAPE_PANELS, TAB_PANELS, SCROLL_PANELS, IMAGE_PANELS, FRAME_PANELS, MENU_BAR_PANELS, CURVE_PANELS } from './componentPanels.js';
import { serializePanel } from '../src/CE_Application/stores/panelModel.js';

const PANELS = join(import.meta.dirname, '../../panels');

export const COLLECTIONS = Object.freeze({
  films: { folder: 'Film Festival', list: FILMS },
  songs: { folder: 'Song Book', list: SONGS },
  mechanisms: { folder: 'Mechanisms', list: MECHANISMS },
  gallery: { folder: 'Gallery', list: GALLERY },
  synths: { folder: 'Animated Synths', list: SYNTHS },
  // Showpieces: every engine of the animation editor at work at once, on panels played as instruments.
  showpieces: { folder: 'Showpieces', list: SHOWPIECES },
  // Components: a folder a component, a panel a group of its built-in animation presets.
  knob: { folder: 'Components/Knob', list: KNOB_PANELS },
  slider: { folder: 'Components/Slider', list: SLIDER_PANELS },
  button: { folder: 'Components/Button', list: BUTTON_PANELS },
  choice: { folder: 'Components/Choice group', list: CHOICE_PANELS },
  meter: { folder: 'Components/Meter', list: METER_PANELS },
  lcd: { folder: 'Components/LCD', list: LCD_PANELS },
  keyboard: { folder: 'Components/Keyboard', list: KEYBOARD_PANELS },
  pixel: { folder: 'Components/Pixel Display', list: PIXEL_PANELS },
  envelope: { folder: 'Components/Envelope', list: ENVELOPE_PANELS },
  joystick: { folder: 'Components/XY pad', list: JOYSTICK_PANELS },
  stepseq: { folder: 'Components/Step Sequencer', list: STEP_SEQUENCER_PANELS },
  wheel: { folder: 'Components/Pitch and mod wheels', list: WHEEL_PANELS },
  drumpads: { folder: 'Components/Drum Pads', list: DRUM_PAD_PANELS },
  crossfader: { folder: 'Components/Crossfader', list: CROSSFADER_PANELS },
  chordarp: { folder: 'Components/Chord Pad and Arp', list: CHORD_ARP_PANELS },
  noteribbon: { folder: 'Components/Note Ribbon', list: NOTE_RIBBON_PANELS },
  transport: { folder: 'Components/Transport', list: TRANSPORT_PANELS },
  matrix: { folder: 'Components/Matrix', list: MATRIX_PANELS },
  looper: { folder: 'Components/Looper', list: LOOPER_PANELS },
  macro: { folder: 'Components/Macro', list: MACRO_PANELS },
  turing: { folder: 'Components/Turing machine', list: TURING_PANELS },
  recorder: { folder: 'Components/Recorder', list: RECORDER_PANELS },
  orbit: { folder: 'Components/Orbit', list: ORBIT_PANELS },
  kinetic: { folder: 'Components/Kinetic', list: KINETIC_PANELS },
  constellation: { folder: 'Components/Constellation', list: CONSTELLATION_PANELS },
  timbre: { folder: 'Components/Timbre', list: TIMBRE_PANELS },
  router: { folder: 'Components/Router', list: ROUTER_PANELS },
  phrase: { folder: 'Components/Phrase', list: PHRASE_PANELS },
  setlist: { folder: 'Components/Setlist', list: SETLIST_PANELS },
  harmoniser: { folder: 'Components/Harmoniser', list: HARMONISER_PANELS },
  splitzone: { folder: 'Components/Split Zone', list: SPLIT_ZONE_PANELS },
  constraint: { folder: 'Components/Constraint', list: CONSTRAINT_PANELS },
  numpad: { folder: 'Components/Numpad', list: NUMPAD_PANELS },
  panic: { folder: 'Components/Panic', list: PANIC_PANELS },
  strip: { folder: 'Components/Touch strip', list: STRIP_PANELS },
  label: { folder: 'Components/Label', list: LABEL_PANELS },
  combobox: { folder: 'Components/Combobox', list: COMBOBOX_PANELS },
  listbox: { folder: 'Components/Listbox', list: LISTBOX_PANELS },
  textinput: { folder: 'Components/Text input', list: TEXT_INPUT_PANELS },
  number: { folder: 'Components/Number', list: NUMBER_PANELS },
  range: { folder: 'Components/Range', list: RANGE_PANELS },
  progress: { folder: 'Components/Progress bar', list: PROGRESS_PANELS },
  shape: { folder: 'Components/Shape', list: SHAPE_PANELS },
  tabContainer: { folder: 'Components/Tab container', list: TAB_PANELS },
  scrollArea: { folder: 'Components/Scroll area', list: SCROLL_PANELS },
  image: { folder: 'Components/Image', list: IMAGE_PANELS },
  group: { folder: 'Components/Group and Container', list: FRAME_PANELS },
  menuBar: { folder: 'Components/Menu Bar', list: MENU_BAR_PANELS },
  curveDisplay: { folder: 'Components/Curve Display', list: CURVE_PANELS },
});

/** The folder a collection is written to. */
export const collectionDir = (key) => join(PANELS, COLLECTIONS[key].folder);

/** One panel of a collection by its id, as the editor opens it, or null. */
export function collectionPanel(key, id) {
  const entry = COLLECTIONS[key].list.find(([name]) => name === id);
  return entry ? entry[1]() : null;
}

/** The committed file for one panel of a collection: where it goes and exactly what it holds. */
export function collectionFile(key, id) {
  const panel = collectionPanel(key, id);
  return { path: join(collectionDir(key), `${panel.name}.conspire`), text: `${serializePanel(panel)}\n` };
}
