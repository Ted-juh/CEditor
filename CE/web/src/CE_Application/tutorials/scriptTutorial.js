/**
 * Your first script: a knob on a panel, the Script Editor opened from the bar above the canvas, a
 * Runtime script attached to the knob, a handler that logs the knob's value, scripts enabled, the knob
 * turned in Preview, and the handler's lines read in Test / Trace. The steps of
 * docs/scripting-getting-started.md, sections 1 to 4, with a log line in place of a second control.
 *
 * The context (stores/tutorial.js) gives: anyPanel, knob, knobSelected, knobSession, previewOn, tab
 * (the tab in front, { type, id }), frontPanelId, scripts (the panel's), baseline and find.
 */
import { knobValue } from './synthTutorial.js';
import { PRODUCT_NAME } from '../product.js';

const attr = (value) => `"${String(value).replace(/["\\]/g, '\\$&')}"`;
const knobTarget = (ctx) => (ctx.knob ? `[data-control-id=${attr(ctx.knob._children.Core.id)}]` : null);
const knobName = (ctx) => String(ctx.knob?._children?.Core?.name ?? '');
/** The newest script that runs when a value changes. */
export const newestValueScript = (scripts) => [...(scripts ?? [])].reverse().find((s) => s?.event === 'onValueChanged') ?? null;
const valueScripts = (scripts) => (scripts ?? []).filter((s) => s?.event === 'onValueChanged').length;
const inScripts = (ctx) => ctx.tab?.type === 'script';
const panelTab = (ctx) => (ctx.frontPanelId != null ? `[data-tour-tab=${attr(`panel:${ctx.frontPanelId}`)}]` : '[data-tour="tab-panel"]');

export const scriptTutorial = {
  id: 'script',
  title: 'Your first script',
  summary: 'Attach a script to a knob, have it log the knob\'s value, and watch it run.',
  steps: [
    {
      id: 'panel',
      title: 'A panel to work on',
      text: 'A script belongs to a panel. Open a panel, or make a new one.',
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
      text: 'The script will answer this knob. If the panel has a knob already, this step is done.',
      hints: [
        { when: (ctx) => ctx.tab?.type !== 'panel', target: panelTab, text: 'Click the panel\'s tab.' },
        { target: '[data-tour="insert-Knob"]', area: '.insert-flyout', text: 'Click Knob.' },
        { target: '[data-tour="insert-group-values"]', text: 'Point at Values & Sliders in the left rail.' },
      ],
      done: (ctx) => !!ctx.knob,
    },
    {
      id: 'open',
      title: 'Open the Script Editor',
      text: 'Scripts are written in the Behavior Designer, which opens in a tab of its own beside the panel. The Scripts button above the canvas opens it.',
      free: true,
      hints: [
        { when: (ctx) => ctx.tab?.type !== 'panel', target: panelTab, text: 'Click the panel\'s tab.' },
        { when: (ctx) => ctx.previewOn, target: '[data-tour="preview"]', text: 'Stop Preview first: in Preview, a click plays the knob rather than selecting it.' },
        { when: (ctx) => !ctx.knobSelected, target: knobTarget, text: 'Click your knob to select it.' },
        { target: '[data-tour="scripts-open"]', text: 'Click Scripts in the bar above the canvas.' },
      ],
      done: (ctx) => inScripts(ctx),
    },
    {
      id: 'new',
      title: 'A script that answers a knob',
      text: 'The list on the left groups scripts by when they run. Runtime scripts answer what happens while the panel is used: a value changing, a click, MIDI arriving.',
      hints: [
        { target: '[data-tour="script-new-runtime"]', text: 'Click + beside Runtime. The new script runs on onValueChanged: the moment a control\'s value settles.' },
      ],
      done: (ctx) => valueScripts(ctx.scripts) > (ctx.baseline.valueScripts ?? 0),
    },
    {
      id: 'attach',
      title: 'Attach it to the knob',
      text: 'A new script answers every control on the panel. Attached control narrows it to one.',
      free: true,
      hints: [
        { target: '[data-tour="script-target"]', text: (ctx) => `Choose ${knobName(ctx) || 'your knob'} in Attached control.` },
      ],
      done: (ctx) => !!knobName(ctx) && String(newestValueScript(ctx.scripts)?.target ?? '').toLowerCase() === knobName(ctx).toLowerCase(),
    },
    {
      id: 'write',
      title: 'Write the handler',
      text: 'A script runs the function named after its event, here onValueChanged, with the knob\'s new value. log writes a line to the trace console.',
      free: true,
      hints: [
        {
          target: '[data-tour="code-editor"]',
          text: 'Add the log line inside the function, as here. The picker on the right lists every command, and inserts it for you.',
          code: 'function onValueChanged(value)\n  log("The knob is at " .. value)\nend',
        },
      ],
      done: (ctx) => /\blog\s*\(/.test(String(newestValueScript(ctx.scripts)?.source ?? '')),
    },
    {
      id: 'trust',
      title: 'Let it run',
      text: `${PRODUCT_NAME} pauses a panel's scripts until you say you trust them, because a script can send MIDI to your instruments. It asks again after each change to the code.`,
      hints: [
        { target: '[data-tour="scripts-trust"]', text: 'Click Enable scripts for this session.' },
      ],
      done: (ctx) => !ctx.find('[data-tour="scripts-trust"]'),
    },
    {
      id: 'back',
      title: 'Back to the panel',
      text: 'The panel and its scripts are two tabs of one document. Your script runs on the panel.',
      hints: [
        { target: panelTab, text: 'Click the panel\'s tab.' },
      ],
      done: (ctx) => ctx.tab?.type === 'panel',
    },
    {
      id: 'try',
      title: 'Turn the knob',
      text: 'Preview runs the panel with its scripts. Each time the knob comes to rest, your handler runs.',
      hints: [
        { when: (ctx) => !ctx.previewOn, target: '[data-tour="preview"]', text: 'Click Preview.' },
        { target: knobTarget, text: 'Drag the knob up or down.' },
      ],
      done: (ctx) => ctx.previewOn && knobValue(ctx.knobSession) !== null && knobValue(ctx.knobSession) !== ctx.baseline.knobValue,
    },
    {
      id: 'trace',
      title: 'Read what it did',
      text: 'Test / Trace lists each handler as it runs, every log line and every error. When something a script should do does not happen, look here first.',
      manual: 'Finish',
      free: true,
      hints: [
        { when: (ctx) => !inScripts(ctx), target: '[data-tour="tab-script"]', text: 'Click the Scripts tab.' },
        { when: (ctx) => !ctx.find('[data-tour="script-trace"].active'), target: '[data-tour="script-trace"]', text: 'Click Test / Trace.' },
        { target: '[data-tour-zone="script-trace"]', text: 'Your line is here: the handler ran when the knob came to rest, with its value. Preview puts the panel back as it was when you turn it off. That is the whole tutorial.' },
      ],
    },
  ],
};
