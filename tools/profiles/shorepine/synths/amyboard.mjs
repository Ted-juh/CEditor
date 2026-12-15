// Shorepine AMYboard: the controllers of its default synth, patch 257 ("amyboard default").
//
// The board has no fixed controller map. A synth's controllers are `ic` commands, set by its patch
// or its sketch, per MIDI channel. These are the ones the firmware's default patch carries, which
// the board loads on channel 1 at start (`i1K257iv6`, tulip/shared/amyboard-py/amyboard.py). A
// sketch that sets its own, or another patch, answers to other controllers or to none.

export default {
  id: 'shorepine-amyboard',
  name: 'Shorepine AMYboard',
  family: 'AMYboard',
  description: 'Shorepine AMYboard: the twelve controllers of its default synth (patch 257), as the firmware\'s patch sets them.',
  document: {
    title: 'AMY amy/headers.py: amyboard_patch_cc_defs',
    file: 'headers.py',
    // The commit of shorepine/amy that shorepine/tulipcc c7838ab (2026-12-13) builds the firmware from.
    commit: 'ee351f2d628e46fa7779311d2ce77b74f4111632',
    url: 'https://raw.githubusercontent.com/shorepine/amy/ee351f2d628e46fa7779311d2ce77b74f4111632/amy/headers.py',
  },
  list: 'amyboard_patch_cc_defs',
  // The editor's own sections for the same knobs (tulip/amyboardweb/static/amy_parameters.js).
  groupOf: (name) => (/^VCF/.test(name) ? 'VCF' : /^LFO/.test(name) ? 'LFO' : /^ADSR/.test(name) ? 'ADSR' : /chorus|reverb|echo/.test(name) ? 'Effects' : 'Synth'),
  notes: [
    'The AMYboard has no fixed controller map: a synth answers to the controllers its patch or sketch sets (AMY\'s `ic` command), per MIDI channel. These are the default patch\'s, on the channel it is loaded on (1 at start). After a sketch or the web editor changes them, or on a channel with another patch, they are not these.',
    'A value is the controller\'s 0 - 127. What it comes to on the board (a frequency, a time, a level) is the patch\'s mapping, printed in each parameter\'s description and not converted here.',
  ],
};
