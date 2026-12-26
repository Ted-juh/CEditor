# Forger, one component at a time

**Proposal for Michael · step 11.1 · no implementation yet**

Make a knob in Forger, animate it, save it, then open it in CONspire. The same artwork, values, states and animation should come across.

## What already works

The Component Designer already edits a document containing one control. The editor chooses that document or a panel selection. The Animation tab still looks for its target in the active panel. Its preview can load the whole panel renderer.

[Source map with imports, calls and subscriptions](FORGER-REFERENCES.md) · main `60d5fdf`. Start with `EditorCanvas.svelte` 285–301,1008, `componentWorkspace.js` 64–104,138 and `AnimationTab.svelte` 163–176,336–355.

## How to separate it

1. Follow #101. Pass the surface and Animation tab a small `forgerHost` with the current control, edit and delete operations, undo groups, library access and file actions. CONspire supplies its existing selection and undo system. Forger supplies its own document, undo history, unsaved flag and close prompt. A drag is one undo step. Zoom leaves the document clean.
2. Share the control registry, section reader, renderers, colours, control sets and animation presets. Keep preview, layers and playback local. In Forger, Animation always targets this control. Panel selection, updating other copies, scene timelines and scripting stay in CONspire.
3. Use the existing component and control-set files. Test both in CONspire. Export a PNG filmstrip and try it in another program. Say at export that only value-driven frames are included. Hover, loops and text effects are left out.

## Decisions for Michael

- **One document or several tabs at launch?** I recommend one open component for the first version. CONspire keeps its tabs.
- **Should a library save change existing panels?** I recommend no. Let the user update copies explicitly in CONspire so a new design cannot silently change a finished panel.
