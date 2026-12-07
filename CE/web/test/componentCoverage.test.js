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
  // Stored and read by NOTHING. Found by the same audit that produced this test: the Envelope
  // editor has no control for any of the three and no renderer mentions them. A verb for a field
  // nobody reads would be a lie in the reference, so they stay out until something consumes them.
  'envelope.xLabel': 'stored and read by nothing — no editor control, no renderer use',
  'envelope.yLabel': 'ditto',
  'envelope.timeUnit': 'ditto',
  // Collections whose shape belongs to the component's own editor.
  'timbre.targets': 'the morph targets a Timbre pad blends between — an authoring choice (open)',
  'constellation.targets': 'ditto (open)',
  'constellation.presets': 'ditto (open)',
  'matrix.rows': 'the matrix names its own axes from the panel (open)',
  'matrix.cols': 'ditto (open)',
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
