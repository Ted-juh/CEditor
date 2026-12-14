// The order the animation preset library lists the components' built-in presets in
// (stores/animationPresetLibrary.js COMPONENT_PRESETS): the order the Components showcase was built in.
//
// Held once, here. Each component's own preset test asserts it, so the order cannot change by accident;
// a new component is added to the list once, rather than to every test that used to spell it out
// (docs/design/animation-editor-handoff.md, item 5).
export const COMPONENT_ORDER = Object.freeze([
  'Knob', 'Slider', 'Button', 'Choice group', 'Meter', 'LCD', 'Keyboard', 'Pixel Display', 'Envelope',
  'XY pad', 'Step Sequencer', 'Pitch and mod wheels', 'Drum Pads', 'Crossfader', 'Chord Pad and Arp',
  'Note Ribbon', 'Transport', 'Matrix', 'Looper', 'Macro', 'Turing machine', 'Recorder', 'Orbit', 'Kinetic',
  'Constellation', 'Timbre', 'Router', 'Phrase', 'Setlist', 'Harmoniser', 'SplitZone', 'Constraint', 'Numpad',
  'Panic', 'Touch strip', 'Label', 'Combobox', 'Listbox', 'Text input', 'Number', 'Range', 'Progress bar',
  'Shape', 'Tab container', 'Scroll area', 'Image', 'Group and Container', 'Menu Bar',
  'Curve Display',
]);
