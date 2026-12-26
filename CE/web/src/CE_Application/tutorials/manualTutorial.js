/**
 * A device profile from a manual: a new profile in the Device Profile Designer, the synth's manual
 * opened in From the manual (a PDF with text, a scan, or photographs of the pages), the MIDI chart
 * found and its rows checked, the profile started from them, the manual's message format added where
 * it explains one, the format checked on the synth in Capture, and the profile saved. Everything read
 * from a manual stays unconfirmed until the synth confirms it; the tutorial says so where it matters.
 *
 * Its steps read the screen through `find` alone: what the Designer shows says how far the person got.
 */

import { PRODUCT_NAME } from '../product.js';

const screenOpen = (ctx, id) => !!ctx.find(`[data-tour="dpd-${id}"].active`);
const formatAdded = (ctx) => !!ctx.find('[data-tour="manual-verify-format"]');

export const manualTutorial = {
  id: 'manual',
  title: 'A device profile from a manual',
  summary: 'Read a synth\'s MIDI chart from its manual into a new device profile, and check it on the synth.',
  steps: [
    {
      id: 'designer',
      title: 'A new device profile',
      text: 'A device profile lists every setting of a synth and the MIDI that changes it. Interrogator (device profiles) makes one; it opens in a tab of its own.',
      hints: [
        { target: '[data-tour="menu-new-device-profile"]', area: '.dropdown', text: 'Click New Device Profile.' },
        { target: '[data-tour="menu-File"]', text: 'Open the File menu.' },
      ],
      done: (ctx) => !!ctx.find('[data-tour="dpd-manual"]'),
    },
    {
      id: 'screen',
      title: 'From the manual',
      text: 'The list on the left holds the Designer\'s screens. From the manual reads a synth\'s MIDI chart out of its manual.',
      hints: [
        { target: '[data-tour="dpd-manual"]', text: 'Click From the manual.' },
      ],
      done: (ctx) => screenOpen(ctx, 'manual'),
    },
    {
      id: 'open',
      title: 'Open the manual',
      text: 'A PDF of the manual, with text or scanned, a plain-text copy of its chart, or photographs of the pages. Windows asks which; the tutorial waits.',
      free: true,
      hints: [
        { when: (ctx) => !screenOpen(ctx, 'manual'), target: '[data-tour="dpd-manual"]', text: 'Click From the manual.' },
        { target: '[data-tour="manual-open"]', text: 'Click Open a manual, or drop the file on this bar.' },
      ],
      done: (ctx) => !!ctx.find('.screen.active .mi-file'),
    },
    {
      id: 'chart',
      title: 'Find the chart',
      text: 'The reader looks for the manual\'s MIDI chart: a CC number beside a name, or a table of addresses. Each row it found is a setting, shown beside the page it came from.',
      manual: 'Next',
      free: true,
      hints: [
        { target: '[data-tour="manual-reading"]', text: 'The pages are being read from their pictures. This takes a few seconds a page.' },
        { target: '[data-tour="manual-pictures"]', text: 'This manual is a scan. Go to the first page of its MIDI chart, set the pages to read, and click Read: only those pages are read, a few seconds each.' },
        { target: '[data-tour="manual-rows"]', text: 'Click a row to see where on the page it came from, and untick any that are wrong. Rows the reader was unsure of are flagged. Then click Next.' },
        { text: 'No rows were found. Try the page with the MIDI chart, or another copy of the manual. Click Next to go on.' },
      ],
    },
    {
      id: 'start',
      title: 'Start the profile',
      text: 'The ticked rows become the profile\'s parameters. Every one stays unconfirmed until the synth confirms it.',
      free: true,
      hints: [
        { target: '[data-tour="manual-add"]', area: '.screen.active .mi-finish', text: 'Type the synth\'s name in Device, then click the button to start the profile from these.' },
      ],
      done: (ctx) => !!ctx.find('[data-tour="manual-verify"]') || formatAdded(ctx),
    },
    {
      id: 'format',
      title: 'How its messages are built',
      text: 'Where the manual explains its SysEx messages, Message format shows what was read: the IDs, the checksum and each message, with the page as proof. A manual with no such section has nothing to add here.',
      free: true,
      hints: [
        { when: (ctx) => !ctx.find('[data-tour="manual-format"].on'), target: '[data-tour="manual-format"]', text: 'Click Message format.' },
        { target: '[data-tour="manual-add-format"]', area: '.screen.active .mi-finish', text: 'Check the checksum and the messages against the page, then click Add.' },
      ],
      done: (ctx) => !ctx.find('[data-tour="manual-format"]') || formatAdded(ctx),
    },
    {
      id: 'capture',
      title: 'Check it on the synth',
      text: 'Capture checks what the manual says against the synth itself. Connect the synth and choose its ports in Ports, in the dock, first.',
      free: true,
      hints: [
        { target: '[data-tour="manual-verify-format"]', text: 'Click Check it on the synth.' },
        { target: '[data-tour="manual-verify"]', text: 'Click Check them on the synth.' },
        { target: '[data-tour="dpd-capture"]', text: 'Click Capture.' },
      ],
      done: (ctx) => screenOpen(ctx, 'capture'),
    },
    {
      id: 'ask',
      title: 'Ask the synth',
      text: 'Ask the synth sends one of the profile\'s requests, and an answer that fits confirms the message format. Listen does the same with a dump you send from the synth\'s menu. Once it answers, Write and read back confirms a parameter\'s address.',
      manual: 'Next',
      free: true,
      hints: [
        { target: '[data-tour="capture-ask"]', side: 'below', text: 'Click Ask the synth, and see what it answers. Then click Next.' },
        { when: (ctx) => !screenOpen(ctx, 'capture'), target: '[data-tour="dpd-capture"]', text: 'Click Capture.' },
        { text: 'Move a control on the synth and watch it appear in Capture. Then click Next.' },
      ],
    },
    {
      id: 'save',
      title: 'Save it',
      text: `Save to engine keeps the profile in ${PRODUCT_NAME}'s library, ready for any panel. Export portable profile writes a file to share.`,
      free: true,
      hints: [
        { target: '[data-tour="dpd-save"]', text: 'Click Save to engine. That is the whole tutorial.' },
      ],
      done: (ctx) => /Saved \u2713/.test(ctx.find('.stagefoot .ft')?.textContent ?? ''),
    },
  ],
};
