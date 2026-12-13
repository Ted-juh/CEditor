import { ADDITIONAL_DIRECTIONS, additionalNumberFamily } from './additionalControlSets.js';
import { setAnatomy } from './controlAnatomy.js';
import { KNOB_FORMS_AS_PARTS, knobFormFamily } from './knobFormParts.js';
import { buttonFormFamily } from './buttonFormParts.js';
import { meterFormFamily } from './meterFormParts.js';
import { CROSSFADER_FACTORY_LOOK, CROSSFADER_LOOK_FIELDS, crossfaderStyleFamily } from './crossfaderFormParts.js';
import { RIBBON_LOOK_FIELDS, ribbonStyleFamily } from './ribbonFormParts.js';
// Visual properties only. Musical values, routing, gestures and authored edits remain local.
// Each row is a design direction, not a new name for a palette.
export const STARTER_CONTROL_SETS = [
  { id: 'graphite', title: 'Flat / essential', detail: 'Flat discs, sliding tabs, broad action tiles and continuous bars.', pad: 'flat', radius: 6, handle: 'round', meter: 0, ribbon: 'strip', matrix: 'bar' },
  { id: 'blueprint', title: 'Technical / outline', detail: 'Exposed rotating pointers, crosshair keys, knife switches and ruler cursors.', pad: 'outline', radius: 0, handle: 'ring', meter: 12, ribbon: 'strip', matrix: 'dot' },
  { id: 'pop', title: 'Playful / print', detail: 'Rotating folded tabs, paper keys, sliding bookmarks and tally tickets.', pad: 'raised', radius: 24, handle: 'round', meter: 8, ribbon: 'strip', matrix: 'dot' },
  { id: 'soft', title: 'Soft / relief', detail: 'Moulded pebble dials, compressing cushions, oval rockers and capsule meters.', pad: 'raised', radius: 16, handle: 'round', meter: 0, ribbon: 'wheel', matrix: 'bar' },
  { id: 'frost', title: 'Frosted / translucent', detail: 'Open rotating rings, glass-disc keys, orbit switches and translucent columns.', pad: 'glass', radius: 18, handle: 'ring', meter: 0, ribbon: 'strip', matrix: 'dot' },
  { id: 'obsidian', title: 'Glass / illuminated', detail: 'Optical lenses, touch strips, split switches and mechanical digit windows.', pad: 'glass', radius: 7, handle: 'ring', meter: 24, ribbon: 'strip', matrix: 'dot' },
  { id: 'console', title: 'Studio / console', detail: 'Skirted pointer dials, piano keys, latching caps and live VU needles.', pad: 'inset', radius: 2, handle: 'blade', meter: 20, ribbon: 'wheel3d', matrix: 'bar' },
  { id: 'carbon', title: 'Performance / rubber', detail: 'Grooved rollers, recessed rubber pads, bending straps and raised meter blocks.', pad: 'inset', radius: 9, handle: 'blade', meter: 16, ribbon: 'wheel3d', matrix: 'bar' },
  { id: 'machined', title: 'Precision / metal', detail: 'Vernier scales, hexagonal plungers, sliding bolts and instrument needle dials.', pad: 'raised', radius: 3, handle: 'block', meter: 30, ribbon: 'wheel3d', matrix: 'bar' },
  { id: 'tolex', title: 'Vintage / bakelite', detail: 'Radio tuning windows, typewriter keys, Bakelite levers and arched needle meters.', pad: 'raised', radius: 10, handle: 'block', meter: 10, ribbon: 'wheel3d', matrix: 'dot' },
  { id: 'field', title: 'Field / instrument', detail: 'Scalloped selectors, guarded keys and toggles, and flag-style indicators.', pad: 'chamfer', radius: 8, handle: 'block', meter: 12, ribbon: 'wheel', matrix: 'bar' },
  { id: 'phosphor', title: 'Signal / LED', detail: 'Segment encoders, pixel keys, binary switch cells and dot-array meters.', pad: 'outline', radius: 3, handle: 'ring', meter: 32, ribbon: 'strip', matrix: 'dot' },
  ...ADDITIONAL_DIRECTIONS,
];

const DIRECTIONS = new Map(STARTER_CONTROL_SETS.map((entry) => [entry.id, entry]));

// The step sequencer's cell for the twelve starting directions, which name no pad form of their
// own: a shape that says what their keys are (Blueprint's crosshair keys, Soft's cushions, Field's
// guarded keys). The additional directions carry `padForm` and keep it.
const STEP_CELLS = {
  // Graphite's flat discs, for the designed Graphite (Graphite itself takes no direction).
  graphite: 'porthole',
  blueprint: 'diamond', pop: 'petal', soft: 'pod', frost: 'porthole', obsidian: 'shutter', console: 'ribbed',
  carbon: 'concertina', machined: 'hex', tolex: 'reel', field: 'shield', phosphor: 'hex',
};
export function starterDirection(id) { return DIRECTIONS.get(id) ?? null; }

// The remaining catalogue reuses the nearest family grammar. The picker distinguishes the
// twelve starting points from these additional finishes rather than promising thirty forms.
const RELATED = {
  ivory: 'blueprint', atelier: 'blueprint', ember: 'carbon', neon: 'obsidian',
  backlit: 'carbon', eurorack: 'phosphor', chrome: 'console', rackmount: 'console',
  anodised: 'machined', aerospace: 'machined', laboratory: 'machined', ladder: 'field',
  // Keyed by set id. Saddle and Ceramic were keyed by their file names ('saddle-brass',
  // 'ceramic-oak'), found no direction, and stayed recolours of twenty-odd controls.
  walnut: 'tolex', valve: 'tolex', reel: 'tolex', saddle: 'tolex',
  ceramic: 'soft', receiver: 'tolex',
  // The designed Graphite draws in Graphite's own direction, which Graphite itself does not take.
  'graphite-studio': 'graphite',
};
// Those two were drawn with knobs and buttons of their own (Saddle's cream caps on brass skirts,
// Ceramic's white caps with a blue arc), which the typo happened to protect. They keep them: the
// direction fills the controls they had no design for, not the ones they had. The designed
// Graphite keeps Graphite's flat buttons and switch: a button that carries its legend on its own
// face is what the set every new panel starts on should insert. The direction's tiles and sliding
// tabs, a key drawn beside its caption, stay one click away, and are what Graphite's starter draws.
// Its meters are its own too, the bar the plain meter draws, with an arc and segments among its
// orientations and settings: the direction's bar form, in its 160 by 100 frame, drew every meter on a
// new panel as a sliver in the middle of its box (2026-12-09). The form fills its box now
// (utils/meterBoxLayout.js), and stays a click away under Control design.
const BUTTON_TYPES = ['Button', 'MomentaryButton', 'ToggleButton', 'TimedButton', 'OneShotButton'];
const OWN_MECHANISMS = { saddle: 'all', ceramic: 'all', 'graphite-studio': [...BUTTON_TYPES, 'Meter', 'ProgressBar'] };
const keepsOwn = (id, type) => OWN_MECHANISMS[id] === 'all' || (OWN_MECHANISMS[id] ?? []).includes(type);

export function extendControlSet(set) {
  // Graphite remains the compatibility baseline for existing documents.
  if (set.id === 'graphite') return set;
  const d = starterDirection(set.id) ?? starterDirection(RELATED[set.id]);
  if (!d) return set;
  const families = { ...set.families };
  const face = set.families?.Button?.component ?? {};
  // A set role as the colour it names, or '' where it names none.
  function literalOf(value) {
    for (let i = 0; i < 8 && /^\{.+\}$/.test(value ?? ''); i++) value = set.tokens[value.slice(1, -1)];
    return /^[0-9a-f]{8}$/i.test(String(value ?? '')) ? String(value).toUpperCase() : '';
  }
  function inkOn(value) {
    for (let i = 0; i < 8 && /^\{.+\}$/.test(value ?? ''); i++) value = set.tokens[value.slice(1, -1)];
    const raw = String(value ?? '202020');
    const hex = raw.slice(-6), panelHex = String(set.panel?.colour ?? '202020').slice(-6);
    const alpha = raw.length === 8 ? parseInt(raw.slice(0, 2), 16) / 255 : 1;
    const brightness = [0, 2, 4].reduce((sum, offset, index) => {
      const front = parseInt(hex.slice(offset, offset + 2), 16) || 0;
      const back = parseInt(panelHex.slice(offset, offset + 2), 16) || 0;
      return sum + (front * alpha + back * (1 - alpha)) * [.2126, .7152, .0722][index];
    }, 0);
    return brightness > 145 ? 'FF202020' : 'FFF2F2F2';
  }
  const fieldInk = inkOn(set.tokens['control.field']);
  const surfaceInk = inkOn(d.physical ? set.tokens.surface : (face['Background.Fill.colour'] ?? set.tokens.surface));
  const text = { 'Text.Fill.colour': '{text.primary}', 'Text.Font.family': set.type?.legend?.family ?? 'Arial' };
  const frame = Object.fromEntries(Object.entries(face).filter(([path]) => /^(Background|Effects)\./.test(path)));
  const put = (type, component) => { families[type] = { ...families[type], component: { ...component, ...(families[type]?.component ?? {}) } }; };
  for (const type of ['CyclicButton', 'TimedButton', 'OneShotButton', 'RadioButtonGroup']) put(type, face);
  for (const type of ['TextInput', 'Listbox']) put(type, { ...frame, ...text, 'Background.Fill.colour': '{control.field}' });
  put('Listbox', { ...families.Listbox.component, 'Listbox.cardRows': d.radius > 8, 'Listbox.rowHeight': d.radius > 8 ? 32 : 24, 'Listbox.selectionStyle': d.pad === 'outline' ? 'outline' : 'bar', 'Listbox.zebra': d.pad === 'inset', 'Listbox.accentColour': '{accent}' });
  for (const type of ['Group', 'Container', 'TabContainer', 'ScrollArea']) put(type, { ...frame, ...text, 'Background.Fill.gradientEnabled': false, 'Background.Fill.colour': '{control.field}', 'Background.Corners.radius': d.radius });
  put('TabContainer', { ...families.TabContainer.component, 'TabContainer.appearance': ['raised', 'inset', 'chamfer'].includes(d.pad) ? 'hardware' : 'flat', 'TabContainer.accentColour': '{accent}', 'TabContainer.stripColour': '{control.field}', 'TabContainer.tabColour': '{surface}', 'TabContainer.activeTabColour': '{surface.checked}', 'TabContainer.labelColour': '{text.primary}', 'TabContainer.activeLabelColour': '{text.inverse}' });
  for (const type of ['Group', 'Container']) put(type, { 'Frame.accentColour': '{accent}' });
  put('ScrollArea', { ...families.ScrollArea.component, 'ScrollArea.scrollbarSize': d.pad === 'outline' ? 5 : 10, 'ScrollArea.trackColour': '{control.track}', 'ScrollArea.thumbColour': '{control.cap}', 'ScrollArea.accentColour': '{accent}' });
  for (const type of ['Meter', 'ProgressBar']) put(type, {
    ...text, 'Meter.segments': d.meter, 'Meter.segmentGap': d.meter > 20 ? 1 : 3,
    'Meter.rounded': d.radius > 6, 'Meter.thickness': d.pad === 'outline' ? 6 : (d.pad === 'raised' ? 16 : 10),
    'Meter.showTicks': d.meter > 0, 'Meter.trackColour': '{control.track}', 'Meter.fillColour': '{control.fill}', 'Meter.peakColour': '{accent.hot}',
  });
  for (const type of ['Ribbon', 'PitchWheel', 'ModWheel']) put(type, {
    ...text, 'Ribbon.style': d.ribbon, 'Ribbon.showGlow': ['glass', 'outline'].includes(d.pad), 'Ribbon.indicatorSize': d.handle === 'ring' ? 3 : 8,
    'Ribbon.trackColour': '{control.track}', 'Ribbon.fillColour': '{control.fill}', 'Ribbon.indicatorColour': '{control.cap}', 'Ribbon.glowColour': '{accent}', 'Ribbon.wheelColour': '{control.body}',
  });
  put('Crossfader', { ...text, 'Crossfader.handleStyle': d.handle, 'Crossfader.trackSize': d.pad === 'outline' ? 2 : 8, 'Crossfader.handleSize': d.handle === 'blade' ? 34 : 22, 'Crossfader.showGains': d.pad === 'inset', 'Crossfader.trackColour': '{control.track}', 'Crossfader.fillAColour': '{control.fill}', 'Crossfader.fillBColour': '{control.range}', 'Crossfader.handleColour': '{control.cap}' });
  put('DrumPads', { ...text, 'DrumPads.padAppearance': d.pad, 'DrumPads.padRadius': d.radius, 'DrumPads.fieldColour': '{control.field}', 'DrumPads.padColour': '{surface}', 'DrumPads.accentColour': '{accent}', 'DrumPads.hitColour': '{accent.hot}', 'DrumPads.labelColour': '{text.primary}' });
  // A Menu Bar is a plate with lettering on it. The direction says how the lit title is drawn (the
  // way its keys are: outlined, sunk, a capsule of glass), how much room the titles take and how
  // heavy they are; the set's roles colour it, and its menus' lit row is the set's accent.
  const litStyle = { outline: 'outline', inset: 'underline', glass: 'pill', chamfer: 'outline' }[d.pad] ?? 'fill';
  put('MenuBar', {
    ...frame, 'Background.Fill.gradientEnabled': false, 'Background.Fill.colour': '{control.field}', 'Background.Corners.radius': Math.min(d.radius, 14),
    'MenuBar.titleStyle': litStyle, 'MenuBar.titleRadius': Math.min(d.radius, 10),
    'MenuBar.itemPadding': d.radius > 8 ? 14 : 10, 'MenuBar.gap': d.pad === 'outline' ? 0 : (d.radius > 8 ? 6 : 2),
    'MenuBar.bold': ['raised', 'chamfer', 'inset'].includes(d.pad),
    'MenuBar.density': d.radius > 12 ? 'roomy' : (d.pad === 'outline' ? 'compact' : 'normal'),
    'MenuBar.fontFamily': set.type?.legend?.family ?? '',
    'MenuBar.textColour': fieldInk, 'MenuBar.litColour': '{accent}', 'MenuBar.litTextColour': inkOn('{accent}'),
    // Written out: a role is resolved in a property named for a colour, and `accent` is not one.
    'MenuBar.accent': literalOf('{accent}'),
  });
  put('Numpad', { ...frame, ...text, 'Numpad.gap': d.radius > 8 ? 8 : 3, 'Numpad.keyColour': '{surface}', 'Numpad.keyDownColour': '{surface.pressed}', 'Numpad.keyLabelColour': '{text.primary}', 'Numpad.actionColour': '{accent}', 'Numpad.displayColour': '{control.field}', 'Numpad.displayTextColour': '{text.primary}', 'Numpad.borderColour': '{border}' });
  put('Matrix', { ...text, 'Matrix.cellStyle': d.matrix, 'Matrix.rowHeaderW': d.pad === 'outline' ? 60 : 42, 'Matrix.gridColour': '{border}', 'Matrix.posColour': '{accent}', 'Matrix.negColour': '{control.range}', 'Matrix.labelColour': '{text.primary}', 'Matrix.activeColour': '{accent.hot}' });
  put('Envelope', { 'Envelope.fillUnder': d.pad !== 'outline', 'Envelope.lineWidth': d.pad === 'outline' ? 1 : 3, 'Envelope.nodeRadius': d.radius > 8 ? 6 : 3, 'Envelope.lineColour': '{accent}', 'Envelope.fillColour': '{control.field}', 'Envelope.nodeColour': '{control.cap}', 'Envelope.gridColour': '{border}', 'Envelope.sustainColour': '{control.range}', 'Envelope.playheadColour': '{accent.hot}' });
  put('VectorJoystick', { ...text, 'Joystick.puckRadius': d.radius > 8 ? 14 : 7, 'Joystick.showGrid': d.pad !== 'glass', 'Joystick.gridDiv': d.pad === 'outline' ? 8 : 4, 'Joystick.padColour': '{control.field}', 'Joystick.gridColour': '{border}', 'Joystick.crosshairColour': '{accent}', 'Joystick.puckColour': '{control.cap}', 'Joystick.cornerColour': '{text.muted}', 'Joystick.labelColour': '{text.primary}' });
  // A Curve Display is an instrument's graph, as the envelope is: the direction says how heavy its
  // line and dot are and whether it is shaded and ruled, and the set's roles colour it. The shade
  // under the curve is the accent, thinned, written out because a role carries no transparency.
  put('CurveDisplay', { ...text, 'Curve.filled': d.pad !== 'outline', 'Curve.lineWidth': d.pad === 'outline' ? 1 : 3, 'Curve.dotRadius': d.radius > 8 ? 8 : 4, 'Curve.showGrid': d.pad !== 'glass',
    'Curve.padColour': '{control.field}', 'Curve.gridColour': '{border}', 'Curve.lineColour': '{accent}', 'Curve.fillColour': `33${(literalOf('{accent}') || 'FF5B9BD5').slice(2)}`, 'Curve.dotColour': '{control.cap}', 'Curve.labelColour': '{text.primary}' });
  // Specialized renderers have an outer control face as well as their own drawing. A pale
  // design must not leave black factory slabs behind its otherwise themed labels and scales.
  for (const type of ['Crossfader', 'DrumPads', 'Ribbon', 'PitchWheel', 'ModWheel', 'Meter', 'ProgressBar', 'Matrix', 'Envelope', 'VectorJoystick', 'CurveDisplay']) {
    const patch = families[type].component;
    families[type] = { component: { ...frame, 'Background.Fill.gradientEnabled': false, 'Background.Fill.colour': '{control.field}', ...patch, 'Background.Corners.radius': Math.min(d.radius, 14) } };
  }
  for (const [type, section] of [['Matrix', 'Matrix'], ['VectorJoystick', 'Joystick'], ['CurveDisplay', 'Curve']]) families[type].component[`${section}.labelColour`] = fieldInk;
  for (const type of ['Meter', 'ProgressBar']) families[type].component['Text.Fill.colour'] = fieldInk;
  families.Matrix.component['Matrix.cellBg'] = '{control.field}';
  families.DrumPads.component['DrumPads.labelColour'] = inkOn(set.tokens.surface);
  families.Envelope.component['Envelope.fillColour'] = '20000000';
  // Selected cycle/radio states otherwise paint white lettering over a pale metal cap.
  for (const type of ['CyclicButton', 'RadioButtonGroup']) families[type].component['States.Selected'] = {
    _type: 'State', name: 'Selected', group: 'interaction', description: '', enabled: true,
    when: { checked: true }, patches: { component: { 'Background.Border.colour': '{accent.hot}', 'Text.Fill.colour': surfaceInk }, parts: {} },
  };
  // Translucent and light surfaces need an ink chosen against the composited face.
  for (const type of ['Button', 'MomentaryButton', 'ToggleButton', 'CyclicButton', 'TimedButton', 'OneShotButton', 'RadioButtonGroup', 'Combobox']) {
    families[type] = { ...families[type], component: { ...families[type]?.component, 'Text.Fill.colour': surfaceInk } };
  }
  for (const type of ['Knob', 'Button', 'MomentaryButton', 'ToggleButton', 'TimedButton', 'OneShotButton', 'Meter', 'ProgressBar']) {
    if (keepsOwn(set.id, type)) continue;
    // A knob form that is parts now (models/knobFormParts.js): the set's knob family draws it with
    // the knob's own parts, every one of them editable, instead of naming the form.
    const form = setAnatomy(type, d.id);
    // A button, switch or meter form that is parts now (models/buttonFormParts.js,
    // models/meterFormParts.js): the same, with the control's device parts.
    const divisions = ['blueprint', 'machined', 'phosphor'].includes(d.id) ? 24 : 12;
    const deviceRecipe = type === 'Knob' ? null
      : (type === 'Meter' || type === 'ProgressBar')
        ? meterFormFamily(type, form, { ink: inkOn(set.tokens.surface), divisions, face: literalOf('{surface}'), housing: literalOf('{control.track}') })
        : buttonFormFamily(type, form, { ink: inkOn(set.tokens.surface), face: literalOf('{surface}'), housing: literalOf('{control.track}') });
    if (deviceRecipe) {
      const parts = { ...(families[type]?.parts ?? {}) };
      for (const [name, patch] of Object.entries(deviceRecipe.parts)) parts[name] = { ...(parts[name] ?? {}), ...patch };
      families[type] = { ...families[type], component: { ...families[type]?.component, ...deviceRecipe.component }, parts };
      continue;
    }
    if (type === 'Knob' && KNOB_FORMS_AS_PARTS.includes(form)) {
      const recipe = knobFormFamily(form, { ink: inkOn(set.tokens.surface), divisions: ['blueprint', 'machined', 'phosphor'].includes(d.id) ? 24 : 12, face: literalOf('{surface}'), housing: literalOf('{control.track}') });
      const parts = { ...(families.Knob?.parts ?? {}) };
      for (const [name, patch] of Object.entries(recipe.parts)) parts[name] = { ...(parts[name] ?? {}), ...patch };
      families.Knob = { ...families.Knob, component: { ...families.Knob?.component, ...recipe.component }, parts };
      continue;
    }
    families[type] = { ...families[type], component: { ...families[type]?.component,
      'Core.controlForm': setAnatomy(type, d.id),
      'Core.formFaceColour': '{surface}', 'Core.formInkColour': inkOn(set.tokens.surface), 'Core.formLabelColour': '{text.primary}', 'Core.formAccentColour': '{accent}',
      'Core.formHousingColour': '{control.track}',
      'Core.formDivisions': ['blueprint', 'machined', 'phosphor'].includes(d.id) ? 24 : 12,
    } };
  }
  if (d.padForm) {
    Object.assign(families.DrumPads.component, { 'DrumPads.padForm': d.padForm, 'DrumPads.padLayout': d.padLayout });
    families.Number = additionalNumberFamily(d.id);
  }
  const cellForm = d.padForm ?? STEP_CELLS[d.id];
  if (cellForm) {
    families.StepSequencer = { component: { ...(d.physical ? {'Background.Fill.colour':'{control.field}','Background.Fill.gradientEnabled':false} : {}), 'StepSequencer.cellForm': cellForm, 'StepSequencer.cellColour': '{surface}', 'StepSequencer.cellOnColour': '{accent}', 'StepSequencer.labelColour': '{text.primary}', 'StepSequencer.gridColour': '{border}', 'StepSequencer.playheadColour': '{accent}' } };
  }
  // The crossfader's handle, groove and gain bars as its own parts (models/crossfaderFormParts.js),
  // every one of them editable, in the direction's handle style. The section's fields stay, and draw
  // it again should its parts be turned off.
  {
    const x = families.Crossfader.component;
    const recipe = crossfaderStyleFamily(x['Crossfader.handleStyle'], {
      trackSize: x['Crossfader.trackSize'], handleSize: x['Crossfader.handleSize'], showGains: x['Crossfader.showGains'] === true,
    });
    families.Crossfader = {
      ...families.Crossfader,
      parts: { ...(families.Crossfader.parts ?? {}), ...recipe.parts },
      // The parts are these fields drawn as parts. An author who changed one of them (a round handle
      // on a set of blades, a red A fill) keeps the crossfader drawn from its fields, as before.
      partsOnlyWhere: Object.fromEntries(CROSSFADER_LOOK_FIELDS.map((key) => [`Crossfader.${key}`, x[`Crossfader.${key}`] ?? CROSSFADER_FACTORY_LOOK[key]])),
    };
  }
  // The ribbon's, pitch wheel's and mod wheel's style as their own parts (models/ribbonFormParts.js),
  // in the direction's style and indicator size, as the crossfader's: an author who changed one of the
  // fields the parts are made from keeps it drawn from its fields.
  for (const type of ['Ribbon', 'PitchWheel', 'ModWheel']) {
    const x = families[type].component;
    const recipe = ribbonStyleFamily(x['Ribbon.style'], { indicatorSize: x['Ribbon.indicatorSize'] });
    families[type] = {
      ...families[type],
      parts: { ...(families[type].parts ?? {}), ...recipe.parts },
      partsOnlyWhere: Object.fromEntries(RIBBON_LOOK_FIELDS.map((key) => [`Ribbon.${key}`, x[`Ribbon.${key}`]])),
    };
  }
  // A Range is two value fields and two steppers. The fields are the set's value windows, in its
  // corners and line; the steppers are its buttons. Only Background paths: a part has no Effects.
  const buttonFace = Object.fromEntries(Object.entries(face).filter(([path]) => path.startsWith('Background.')));
  const valueWindow = { 'Background.Fill.colour': '{control.field}', 'Background.Corners.radius': Math.min(d.radius, 14), 'Background.Border.enabled': true, 'Background.Border.colour': '{border}', 'Background.Border.thickness': d.pad === 'outline' ? 1 : 1.5, 'Text.Fill.colour': fieldInk };
  const stepper = { 'Background.Corners.radius': Math.min(d.radius, 14), ...buttonFace, 'Text.Fill.colour': surfaceInk };
  const rangeParts = families.Range?.parts ?? {};
  families.Range = { ...families.Range, parts: {
    ...rangeParts,
    lowField: { ...valueWindow, ...(rangeParts.lowField ?? {}) },
    highField: { ...valueWindow, ...(rangeParts.highField ?? {}) },
    decrement: { ...stepper, ...(rangeParts.decrement ?? {}) },
    increment: { ...stepper, ...(rangeParts.increment ?? {}) },
  } };
  return { ...set, families };
}
