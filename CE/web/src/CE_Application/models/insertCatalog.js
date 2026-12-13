/**
 * The single source of truth for what a user can insert into a panel.
 *
 * Both insert surfaces build from this list — the icon rail's category
 * flyouts (which add per-type icons) and the menu bar's Insert menu. They
 * previously kept separate hand-written lists: the menu knew 11 of the 47
 * types, omitted Slider and Knob entirely, and shipped the internal TestBox.
 *
 * An entry is a type, or a type with a `preset`: the same type inserted with `overrides`, for a
 * thing people look for by name that is a setting of a type rather than a type (a Menu Button is a
 * button whose menu opens on a click). `insertKey` tells the two apart wherever entries are keyed.
 */
import { starterBarRows } from '../utils/menuBarModel.js';

export const INSERT_CATEGORIES = [
  {
    id: 'layout',
    label: 'Layout & Display',
    items: [
      { type: 'Background',   label: 'Background' },
      { type: 'Label',        label: 'Label' },
      { type: 'TextInput',    label: 'Text Input' },
      { type: 'Container',    label: 'Container' },
      { type: 'Group',        label: 'Group / Frame' },
      { type: 'TabContainer', label: 'Tabbed Container' },
      { type: 'ScrollArea',   label: 'Scroll Area' },
      { type: 'Image',        label: 'Image' },
      { type: 'LcdDisplay',   label: 'LCD Display' },
      { type: 'PixelDisplay', label: 'Pixel Display' },
      { type: 'Meter',        label: 'Meter' },
      { type: 'CurveDisplay', label: 'Curve Display' },
      { type: 'ProgressBar',  label: 'Progress Bar' },
      { type: 'Shape',        label: 'Shape' },
    ],
  },
  {
    id: 'buttons',
    label: 'Buttons & Choices',
    items: [
      { type: 'MomentaryButton',  label: 'Momentary Button' },
      // Not a type of its own: a button whose own menu opens on a click (utils/menuModel.js), with
      // two rows to start from, since a menu with no rows does not open.
      { type: 'MomentaryButton',  preset: 'menuButton', label: 'Menu Button', overrides: {
        Text: { content: 'Menu' },
        Core: { menu: { opens: 'click', title: '', width: 0, density: 'normal', accent: '', reset: false, rows: [
          { id: 'row1', label: 'First row', hint: '', icon: '', iconName: '', action: 'none', target: '', value: '', run: '', enabled: true, danger: false, parent: '' },
          { id: 'row2', label: 'Second row', hint: '', icon: '', iconName: '', action: 'none', target: '', value: '', run: '', enabled: true, danger: false, parent: '' },
        ] } },
      } },
      { type: 'ToggleButton',     label: 'Toggle Button' },
      { type: 'RadioButtonGroup', label: 'Radio Button Group' },
      { type: 'CyclicButton',     label: 'Cyclic Button' },
      // The bar as one control (utils/menuBarModel.js), with a first set of titles and rows.
      { type: 'MenuBar',          label: 'Menu Bar', overrides: { MenuBar: { rows: starterBarRows() } } },
      { type: 'Combobox',         label: 'Combobox' },
      { type: 'Listbox',          label: 'Listbox' },
      { type: 'TimedButton',      label: 'Timed Button' },
      { type: 'OneShotButton',    label: 'One-Shot Button' },
    ],
  },
  {
    id: 'values',
    label: 'Values & Sliders',
    items: [
      { type: 'Slider',          label: 'Slider' },
      { type: 'Knob',            label: 'Knob' },
      { type: 'Range',           label: 'Range' },
      { type: 'Number',          label: 'Number' },
      { type: 'Crossfader',      label: 'Crossfader' },
      { type: 'Numpad',          label: 'Numpad' },
      { type: 'Ribbon',          label: 'Ribbon' },
      { type: 'PitchWheel',      label: 'Pitch Wheel' },
      { type: 'ModWheel',        label: 'Mod Wheel' },
      { type: 'Macro',           label: 'Macro' },
      { type: 'VectorJoystick',  label: 'Vector Joystick' },
      { type: 'CustomComponent', label: 'Custom Component' },
    ],
  },
  {
    id: 'modulation',
    label: 'Modulation & Routing',
    items: [
      { type: 'Envelope',      label: 'Envelope' },
      { type: 'Matrix',        label: 'Mod Matrix' },
      { type: 'Orbit',         label: 'Orbit Modulator' },
      { type: 'Looper',        label: 'Gesture Looper' },
      { type: 'Router',        label: 'Expression Router' },
      { type: 'Timbre',        label: 'Timbre Space' },
      { type: 'Turing',        label: 'Turing Modulator' },
      { type: 'Kinetic',       label: 'Kinetic Modulator' },
      { type: 'Constellation', label: 'Preset Constellation' },
      { type: 'Constraint',    label: 'Constraint Cell' },
    ],
  },
  {
    id: 'music',
    label: 'Music & Performance',
    items: [
      { type: 'Keyboard',   label: 'Keyboard' },
      { type: 'StepSequencer', label: 'Step Sequencer' },
      { type: 'ChordPad',   label: 'Chord Pad' },
      { type: 'Arp',        label: 'Arpeggiator' },
      { type: 'NoteRibbon', label: 'Ribbon Keyboard' },
      { type: 'DrumPads',   label: 'Drum Pads' },
      { type: 'Phrase',     label: 'Phrase Sequencer (note grid)' },
      { type: 'Recorder',   label: 'Phrase Recorder (record + loop notes)' },
      { type: 'Harmoniser', label: 'Harmoniser (one finger, full chord)' },
      { type: 'SplitZone',  label: 'Zone Splitter (keyboard split)' },
      { type: 'Setlist',    label: 'Setlist (scenes on a footswitch)' },
      { type: 'Transport',  label: 'Transport (master clock)' },
      { type: 'Panic',      label: 'Panic button' },
    ],
  },
];

/** What tells one entry from another: the type, and the preset where it has one. */
export const insertKey = (item) => (item?.preset ? `${item.type}:${item.preset}` : String(item?.type ?? ''));

/** The catalog entry for a type, or for a preset of it. */
export function findInsertItem(type, preset = '') {
  for (const category of INSERT_CATEGORIES) {
    const found = category.items.find((item) => item.type === type && (item.preset ?? '') === (preset ?? ''));
    if (found) return found;
  }
  return null;
}

/** An entry's overrides for addControl, as a copy of its own: the new control must not share rows
 *  with the catalog, or with the last control made from it. */
export const insertOverrides = (item) => (item?.overrides ? JSON.parse(JSON.stringify(item.overrides)) : {});
