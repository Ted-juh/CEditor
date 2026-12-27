/**
 * Your first button: a toggle on a panel of its own, named, coloured, given a look for when it is on,
 * bound to CC 64, tried in Preview, watched in the MIDI monitor, saved, and shown the way to a plug-in.
 * The steps of docs/editor-getting-started.md, done rather than read.
 *
 * The context (stores/tutorial.js) gives each step:
 *   panel       the panel made in step 1, once there is one
 *   panelActive whether it is the panel in front
 *   control     the toggle on it (the selected one, if several)
 *   selected    whether that toggle is selected
 *   previewOn   whether Preview is running
 *   session     its Preview state, { checked }
 *   stateName   the state the inspector edits, '' for the button itself
 *   baseline    what the toggle was when the step began: { fill, on }
 *   find(sel)   the element on screen for a selector, or null
 */
import { isMidiControlBinding } from '../utils/midiControlBindings.js';
import { PRODUCT_NAME } from '../product.js';

const attr = (value) => `"${String(value).replace(/["\\]/g, '\\$&')}"`;
const controlTarget = (ctx) => (ctx.control ? `[data-control-id=${attr(ctx.control._children.Core.id)}]` : null);
const tabOpen = (ctx, id) => !!ctx.find(`[data-tab-id=${attr(id)}][aria-selected="true"]`);
const notSelected = { when: (ctx) => !ctx.selected, target: controlTarget, text: 'Click your button to select it.' };

export const fillColour = (control) => control?._children?.Background?._children?.Fill?.colour ?? '';
export const onColour = (control) => control?._children?.States?._children?.Selected?.patches?.component?.['Background.Fill.colour'] ?? '';
export const labelText = (control) => String(control?._children?.Text?.content ?? '');
export const ccBinding = (control) => (control?._children?.DeviceBindings?.bindings ?? [])
  .find((b) => isMidiControlBinding(b) && (b.message ?? 'cc') === 'cc' && Number(b.controller) > 0) ?? null;

export const buttonTutorial = {
  id: 'button',
  title: 'Your first button',
  summary: 'Make a toggle button, give it a name and colours, have it send CC 64, try it, save it.',
  steps: [
    {
      id: 'panel',
      title: 'Start a panel',
      text: `Everything in ${PRODUCT_NAME} sits on a panel. Make a new one to practise on; your other panels are not touched.`,
      hints: [
        { target: '[data-tour="new-panel-create"]', area: '.dialog[aria-label="New Panel"]', text: 'Give it a name if you like, keep Blank, and click Create Panel.' },
        { target: '[data-tour="menu-new-panel"]', area: '.dropdown', text: 'Click New Panel. Next time, Ctrl+N does the same.' },
        { target: '[data-tour="menu-File"]', text: 'Open the File menu.' },
      ],
      done: (ctx) => !!ctx.panel && ctx.panelActive,
    },
    {
      id: 'insert',
      title: 'Add a button',
      text: 'A toggle button is on or off, and stays that way until it is clicked again. A momentary button is on only while it is held.',
      hints: [
        { target: '[data-tour="insert-ToggleButton"]', area: '.insert-flyout', text: 'Click Toggle Button. You can also drag it onto the panel.' },
        { target: '[data-tour="insert-group-buttons"]', text: 'Point at Buttons & Choices in the left rail.' },
      ],
      done: (ctx) => !!ctx.control,
    },
    {
      id: 'label',
      title: 'Name it',
      text: 'The words on the button are set on the Text tab in Properties.',
      free: true,
      hints: [
        notSelected,
        { when: (ctx) => !tabOpen(ctx, 'text'), target: '[data-tab-id="text"]', text: 'Open the Text tab.' },
        { target: '[data-tour="text-content"]', area: '.text-edit-row', text: 'Type a name, such as Hold, and click OK.' },
      ],
      done: (ctx) => labelText(ctx.control).trim() !== '' && labelText(ctx.control) !== 'Toggle',
    },
    {
      id: 'colour',
      title: 'Give it a colour',
      text: 'The panel\'s control set decides how controls look. A colour you pick here belongs to this button.',
      free: true,
      hints: [
        notSelected,
        { when: (ctx) => !tabOpen(ctx, 'background'), target: '[data-tab-id="background"]', text: 'Open the Background tab.' },
        { target: '[data-path="Background.Fill.colour"]', text: 'Click the swatch next to Colour and pick a colour, or type one in the field.' },
      ],
      done: (ctx) => !!ctx.control && fillColour(ctx.control) !== ctx.baseline.fill,
    },
    {
      id: 'on-colour',
      title: 'A colour for on',
      text: 'A state changes how the button looks while something is true. Selected is the state of a toggle that is on.',
      free: true,
      hints: [
        notSelected,
        { when: (ctx) => ctx.stateName !== 'Selected' && !tabOpen(ctx, 'states'), target: '[data-tab-id="states"]', text: 'Open the States tab.' },
        { when: (ctx) => ctx.stateName !== 'Selected', target: '[data-state-target="Selected"]', text: 'Click Selected. The tabs now change how the button looks when it is on.' },
        { when: (ctx) => !tabOpen(ctx, 'background'), target: '[data-tab-id="background"]', text: 'Open the Background tab again.' },
        { target: '[data-path="Background.Fill.colour"]', text: 'Pick the colour it has while it is on.' },
      ],
      done: (ctx) => !!ctx.control && onColour(ctx.control) !== ctx.baseline.on,
      // The tabs go back to editing the button itself.
      after: (api) => api.editButtonItself(),
    },
    {
      id: 'bind',
      title: 'Send MIDI',
      text: 'A binding says what the button sends. CC 64 is the sustain pedal on most synths: 127 when on, 0 when off.',
      free: true,
      hints: [
        notSelected,
        { when: (ctx) => !tabOpen(ctx, 'devicebindings'), target: '[data-tab-id="devicebindings"]', text: 'Open the Device tab.' },
        { when: (ctx) => !(ctx.control?._children?.DeviceBindings?.bindings ?? []).length, target: '[data-tour="binding-add"]', text: 'Click Add.' },
        { when: (ctx) => !ctx.find('[data-tour="binding-controller"]'), target: '[data-tour="binding-kind"]', text: 'Set Kind to MIDI control (raw CC).' },
        { target: '[data-tour="binding-controller"]', text: 'Type 64 as the Controller and press Enter.' },
      ],
      done: (ctx) => !!ccBinding(ctx.control),
    },
    {
      id: 'try',
      title: 'Try it',
      text: 'Preview runs the panel the way it will run as a plug-in.',
      hints: [
        { when: (ctx) => !ctx.previewOn, target: '[data-tour="preview"]', text: 'Click Preview.' },
        { target: controlTarget, text: 'Click your button. It turns on and takes its on colour. Click again to turn it off.' },
      ],
      done: (ctx) => ctx.previewOn && ctx.session?.checked === true,
    },
    {
      id: 'monitor',
      title: 'See what it sends',
      text: 'The MIDI tab lists the messages the panel sends and receives, with the time, the device and what each one means.',
      manual: 'Next',
      free: true,
      hints: [
        { when: (ctx) => !ctx.find('[data-tour="dock-tab-midi"]'), target: '[data-tour="toggle-display"]', text: 'Open the dock at the bottom.' },
        { when: (ctx) => !ctx.find('[data-tour="dock-tab-midi"][aria-selected="true"]'), target: '[data-tour="dock-tab-midi"]', text: 'Open the MIDI tab.' },
        { target: '[data-tour="dock-tab-midi"]', text: 'With a synth\'s port chosen in Ports, click your button again: CC 64 shows here, 127 for on and 0 for off. Then click Next.' },
      ],
    },
    {
      id: 'save',
      title: 'Save it',
      text: 'A panel is saved as a .conspire file. Windows asks where; the tutorial waits.',
      free: true,
      hints: [
        { target: '[data-tour="menu-save"]', area: '.dropdown', text: 'Click Save.' },
        { target: '[data-tour="menu-File"]', text: 'Open the File menu, or press Ctrl+S.' },
      ],
      done: (ctx) => !!ctx.panel?.filePath && ctx.panel?.modified === false,
    },
    {
      id: 'export',
      title: 'Make it a plug-in',
      text: 'The Export tab builds the panel into a VST3, CLAP or LV2 plug-in for your DAW.',
      manual: 'Finish',
      free: true,
      hints: [
        { when: (ctx) => ctx.previewOn, target: '[data-tour="preview"]', text: 'Stop Preview first.' },
        { when: (ctx) => !ctx.find('[data-tab-id="export"]'), text: 'Click an empty part of the panel, so Properties shows the panel\'s own tabs.' },
        { when: (ctx) => !tabOpen(ctx, 'export'), target: '[data-tab-id="export"]', text: 'Open the Export tab.' },
        { target: '[data-tab-id="export"]', text: 'Name the plug-in and pick its formats here, then click Export Plugin. That is the whole tutorial.' },
      ],
    },
  ],
};
