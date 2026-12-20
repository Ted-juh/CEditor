/**
 * A tour of the dock: its tools in five stages, each tool opened in turn, and what the open one is
 * for said beside it. The words are the editor manual's table of the dock's tools ("The dock tools"),
 * so the two say the same. The Component Designer's own three (Mask, Render, 3D) are not on the
 * dock outside the designer, and are not in the tour.
 *
 * The context (stores/tutorial.js) gives: anyPanel (a panel is in front), dockOpen, dockTab (the tool
 * open now), visited (the tools opened since the tour began) and find.
 */

const tabTarget = (id) => `[data-tour="dock-tab-${id}"]`;
const DOCK = '[data-tour-zone="dock"]';

/**
 * A stage: its tools rung one after another, each hint saying what the tool open now is for and which
 * to open next; once all are open, the last one's words and Next.
 */
export function dockStage({ id, title, text, tools }) {
  const says = (ctx) => tools.find((t) => t.id === ctx.dockTab)?.says ?? '';
  const sentence = (ctx, then) => [says(ctx), then].filter(Boolean).join(' ');
  return {
    id,
    title,
    text,
    manual: 'Next',
    hints: [
      { when: (ctx) => !ctx.dockOpen, target: '[data-tour="toggle-display"]', text: 'Open the dock again.' },
      ...tools.map((tool, i) => ({
        when: (ctx) => tools.slice(0, i).every((t) => ctx.visited.has(t.id)) && !ctx.visited.has(tool.id),
        target: tabTarget(tool.id),
        area: DOCK,
        text: (ctx) => sentence(ctx, `Open ${tool.label}.`),
      })),
      {
        target: (ctx) => (tools.some((t) => t.id === ctx.dockTab) ? tabTarget(ctx.dockTab) : tabTarget(tools.at(-1).id)),
        area: DOCK,
        text: (ctx) => sentence(ctx, 'Try it if you like, then click Next.'),
      },
    ],
  };
}

export const DOCK_STAGES = [
  {
    id: 'look',
    title: 'How things look',
    text: 'The first tools change how the selected control looks. Select a control on the panel to see them at work.',
    tools: [
      { id: 'colors', label: 'Colors', says: 'Colors is the colour picker. When you click a colour swatch anywhere, it opens here, with Cancel and Done.' },
      { id: 'gradient', label: 'Gradient', says: 'Gradient edits a gradient fill.' },
      { id: 'effects', label: 'Effects', says: 'Effects holds the selected control\'s shadows, glows, blur and more, and looks you have saved.' },
      { id: 'type', label: 'Text', says: 'Text has every text setting of the selected control: font, size, spacing, alignment and more.' },
      { id: 'assets', label: 'Assets', says: 'Assets holds a control\'s images, including filmstrips: one image holding every frame of a knob.' },
    ],
  },
  {
    id: 'layout',
    title: 'Laying out the panel',
    text: 'These help you arrange the panel and keep what you need beside it.',
    tools: [
      { id: 'layers', label: 'Layers', says: 'Layers lists the panel\'s layers: add, rename, reorder, hide and lock them, and choose where new controls go.' },
      { id: 'align', label: 'Align', says: 'Align lines up, spaces out, matches the sizes of, arranges and flips the selected controls.' },
      { id: 'viewer', label: 'Viewer', says: 'Viewer shows reference pictures for the panel, such as a photo of the synth, with an eyedropper that saves colours to your swatches.' },
      { id: 'notepad', label: 'Notepad', says: 'Notepad keeps notes with the panel.' },
    ],
  },
  {
    id: 'special',
    title: 'Special controls',
    text: 'Some controls have more to them than Properties can show. These tools edit that part.',
    tools: [
      { id: 'screen', label: 'Screen', says: 'Screen edits LCD and pixel display controls.' },
      { id: 'designer', label: 'Designer', says: 'Designer draws the contents of a Step Sequencer, an Envelope or a Turing Modulator.' },
      { id: 'animation', label: 'Animation', says: 'Animation lists a control\'s animations: what moves, when, and for how long.' },
      { id: 'library', label: 'Library', says: 'Library holds your saved custom components, ready to place.' },
      { id: 'api', label: 'API', says: 'API shows a placed custom component\'s inputs, outputs and properties.' },
    ],
  },
  {
    id: 'midi',
    title: 'MIDI and the synth',
    text: 'These connect the panel to your synth and to itself.',
    tools: [
      { id: 'ports', label: 'Ports', says: 'Ports sets up the MIDI connections and checks them: which ports, which instrument answered, and raw bytes to send.' },
      { id: 'device', label: 'Device', says: 'Device lists the parameters of a device profile, ready to drag onto controls.' },
      { id: 'midi', label: 'MIDI', says: 'MIDI is the monitor: the last 500 messages in and out, each with what it means.' },
      { id: 'routes', label: 'Routes', says: 'Routes links controls to each other, as a list or as patch cords: a knob that moves a fader.' },
      { id: 'snapshots', label: 'Snapshots', says: 'Snapshots saves the values of the whole panel, and recalls, compares, blends and randomises them.' },
    ],
  },
  {
    id: 'check',
    title: 'Checking your work',
    text: 'The last tools tell you whether the panel works and can be used.',
    tools: [
      { id: 'preview', label: 'Preview', says: 'Preview tries out the selected control on its own.' },
      { id: 'access', label: 'Access', says: 'Access shows what screen readers will call each control, and whether every text can be read against what is behind it.' },
      { id: 'console', label: 'Console', says: 'Console shows messages from the program: build output, update checks, MIDI errors.' },
    ],
  },
];

export const dockTour = {
  id: 'dock',
  title: 'A tour of the dock',
  summary: 'The tools in the dock at the bottom of the window, in five stages, each opened and explained.',
  steps: [
    {
      id: 'panel',
      title: 'A panel to look at',
      text: 'The dock works on the panel in front. Open one, or make a new one to look around in.',
      hints: [
        { target: '[data-tour="new-panel-create"]', area: '.dialog[aria-label="New Panel"]', text: 'Keep Blank and click Create Panel.' },
        { target: '[data-tour="menu-new-panel"]', area: '.dropdown', text: 'Click New Panel.' },
        { target: '[data-tour="menu-File"]', text: 'Open the File menu.' },
      ],
      done: (ctx) => ctx.anyPanel,
    },
    {
      id: 'open',
      title: 'Open the dock',
      text: 'The dock is the strip at the bottom of the window. Its tools work on the panel and on the selected control.',
      hints: [
        { target: '[data-tour="toggle-display"]', text: 'Click Dock in the left rail. It opens and closes the dock.' },
      ],
      done: (ctx) => ctx.dockOpen,
    },
    ...DOCK_STAGES.map(dockStage),
    {
      id: 'beside',
      title: 'Two at once',
      text: 'Some tools are better side by side, such as Effects beside Text, or the MIDI monitor beside Ports.',
      manual: 'Finish',
      hints: [
        { when: (ctx) => !ctx.dockOpen, target: '[data-tour="toggle-display"]', text: 'Open the dock again.' },
        { target: '[data-tour="dock-split"]', area: DOCK, text: 'This button opens a second tool beside the first; Alt+click or right-click opens most tools beside. That is the whole tour.' },
      ],
    },
  ],
};
