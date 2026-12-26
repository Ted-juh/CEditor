/**
 * Connect your synth: a knob on a panel, the synth's MIDI ports chosen in Ports, its profile chosen in
 * the dock's Device tool, the knob bound to one of the profile's parameters, Dry Run turned off, the
 * knob turned in Preview, and Sync to read the synth's sound back. The steps of the "Bind the knob"
 * and "Operate and check it" parts of docs/editor-getting-started.md.
 *
 * The context (stores/tutorial.js) gives: anyPanel, dockOpen, dockTab, knob (on the panel in front,
 * the selected one if several), knobSelected, knobSession (its Preview state), mapping (the synth's
 * role, mainSynth: { profileId, midiDestination, midiInput }), previewOn, baseline and find.
 */

import { PRODUCT_NAME } from '../product.js';

const attr = (value) => `"${String(value).replace(/["\\]/g, '\\$&')}"`;
const knobTarget = (ctx) => (ctx.knob ? `[data-control-id=${attr(ctx.knob._children.Core.id)}]` : null);
const tabOpen = (ctx, id) => !!ctx.find(`[data-tab-id=${attr(id)}][aria-selected="true"]`);
const DOCK = '[data-tour-zone="dock"]';
const panelTab = (ctx) => (ctx.frontPanelId != null ? `[data-tour-tab=${attr(`panel:${ctx.frontPanelId}`)}]` : '[data-tour="tab-panel"]');
const knobNotSelected = { when: (ctx) => !ctx.knobSelected, target: knobTarget, text: 'Click your knob to select it.' };
/** The dock open on one of its tools: the hints that get it there. */
const dockOn = (id, label) => [
  { when: (ctx) => !ctx.dockOpen, target: '[data-tour="toggle-display"]', text: 'Open the dock with Dock in the left rail.' },
  { when: (ctx) => ctx.dockTab !== id, target: `[data-tour="dock-tab-${id}"]`, area: DOCK, text: `Open ${label} in the dock.` },
];

/** The knob's value in Preview, while a hand or a binding is moving it; null at rest. */
export const knobValue = (session) => {
  if (!session) return null;
  if (session.valueOverrideEnabled) return Number(session.valueOverride);
  if (session.currentValueOverrideEnabled) return Number(session.currentValueOverride);
  return null;
};
/** The knob's binding to a profile parameter, if it has one. */
export const parameterBinding = (knob) => (knob?._children?.DeviceBindings?.bindings ?? [])
  .find((b) => b?.kind === 'deviceParameter' && String(b.parameterId ?? '') !== '') ?? null;
const portChosen = (port, none) => !!port?.id && port.id !== none;

export const synthTutorial = {
  id: 'synth',
  title: 'Connect your synth',
  summary: 'Choose the synth\'s ports and profile, bind a knob to one of its parameters, and turn it.',
  steps: [
    {
      id: 'panel',
      title: 'A panel to work on',
      text: 'Connect your synth to the computer and switch it on. Then open a panel, or make a new one.',
      hints: [
        { target: '[data-tour="new-panel-create"]', area: '.dialog[aria-label="New Panel"]', text: 'Keep Blank and click Create Panel.' },
        { target: '[data-tour="menu-new-panel"]', area: '.dropdown', text: 'Click New Panel.' },
        { target: '[data-tour="menu-File"]', text: 'Open the File menu.' },
      ],
      done: (ctx) => ctx.anyPanel,
    },
    {
      id: 'knob',
      title: 'Add a knob',
      text: 'A knob will control one setting of your synth. If the panel has a knob already, this step is done.',
      hints: [
        { when: (ctx) => ctx.tab?.type !== 'panel', target: panelTab, text: 'Click the panel\'s tab.' },
        { target: '[data-tour="insert-Knob"]', area: '.insert-flyout', text: 'Click Knob. You can also drag it onto the panel.' },
        { target: '[data-tour="insert-group-values"]', text: 'Point at Values & Sliders in the left rail.' },
      ],
      done: (ctx) => !!ctx.knob,
    },
    {
      id: 'output',
      title: 'Where the synth is',
      text: 'Ports says which MIDI port reaches your synth. Until one is chosen, the panel sends nothing: it is set to Preview Only.',
      free: true,
      hints: [
        ...dockOn('ports', 'Ports'),
        { target: '[data-tour="ports-output"]', area: DOCK, text: 'Choose your synth in Output. A USB synth is listed by its name; on a MIDI interface, choose the port its cable is in.' },
      ],
      done: (ctx) => portChosen(ctx.mapping?.midiDestination, 'previewOnly'),
    },
    {
      id: 'input',
      title: 'Hearing it back',
      text: 'With an input, the panel follows the synth: turn a knob on the synth and the panel moves too. A synth that sends no MIDI back can skip this.',
      free: true,
      hints: [
        ...dockOn('ports', 'Ports'),
        { target: '[data-tour="ports-input"]', area: DOCK, text: 'Choose your synth in Input, or click Skip.' },
      ],
      done: (ctx) => portChosen(ctx.mapping?.midiInput, 'none'),
    },
    {
      id: 'profile',
      title: 'Which synth it is',
      text: `A device profile lists every setting of a synth and the MIDI that changes it, so ${PRODUCT_NAME} knows Cutoff by name. If the right one is already chosen, click Skip.`,
      free: true,
      hints: [
        { target: '[data-tour="profile-use"]', area: '.picker[role="dialog"]', text: 'Search for your synth, choose its profile, and click Use for mainSynth.' },
        ...dockOn('device', 'Device'),
        { target: '[data-tour="device-profile"]', area: DOCK, text: 'Click the profile name to choose your synth.' },
      ],
      done: (ctx) => !!ctx.mapping?.profileId && ctx.mapping.profileId !== ctx.baseline.profileId,
    },
    {
      id: 'bind',
      title: 'Give the knob a setting',
      text: 'The Device tool lists the profile\'s parameters. Clicking one binds it to the selected control, which takes its range and its name.',
      free: true,
      hints: [
        knobNotSelected,
        ...dockOn('device', 'Device'),
        { target: '[data-tour="device-parameters"]', area: DOCK, text: 'Search for a setting, such as Cutoff, and click it in the list.' },
      ],
      done: (ctx) => !!parameterBinding(ctx.knob),
    },
    {
      id: 'dryrun',
      title: 'Let it send',
      text: 'A new binding starts in Dry Run: it shows what it would send, and sends nothing. Turn Dry Run off to send to the synth.',
      free: true,
      hints: [
        knobNotSelected,
        { when: (ctx) => !tabOpen(ctx, 'devicebindings'), target: '[data-tab-id="devicebindings"]', text: 'Open the Device tab in Properties.' },
        { target: '[data-tour="binding-dryrun"]', text: 'Click Dry Run to turn it off.' },
      ],
      done: (ctx) => parameterBinding(ctx.knob)?.dryRun === false,
    },
    {
      id: 'turn',
      title: 'Turn it',
      text: 'In Preview the panel runs as it will as a plug-in, and the knob sends to your synth.',
      hints: [
        { when: (ctx) => !ctx.previewOn, target: '[data-tour="preview"]', text: 'Click Preview.' },
        { target: knobTarget, text: 'Drag the knob up or down, and listen: the synth\'s setting moves with it.' },
      ],
      done: (ctx) => ctx.previewOn && knobValue(ctx.knobSession) !== null && knobValue(ctx.knobSession) !== ctx.baseline.knobValue,
    },
    {
      id: 'sync',
      title: 'Read the synth',
      text: 'Sync asks the synth for its current sound and sets the panel\'s controls to it, where the profile says how. If the synth did not change, Binding status on the Device tab in Properties says what is missing.',
      manual: 'Finish',
      free: true,
      hints: [
        ...dockOn('device', 'Device'),
        { target: '[data-tour="device-sync"]', area: DOCK, text: 'Click Sync to read the synth\'s sound into the panel. That is the whole tutorial.' },
      ],
    },
  ],
};
