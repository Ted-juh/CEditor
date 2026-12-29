// The Player resolves each lane by control name. Check the controls themselves, since a saved
// parameter list may already have collapsed two lanes to one. This module also runs in the browser.
export function validateExportControlNames(panel) {
  const targets = new Set((panel.exportParameters ?? []).map(p => p?.controlName ?? String(p?.id ?? '').split('.')[0]));
  const first = new Map();
  function visit(controls) {
    for (const control of controls) {
      const core = control?._children?.Core;
      if (!core) continue;
      const name = core.name ?? core.id;
      if (name && targets.has(name)) {
        if (first.has(name)) {
          throw new Error(`Cannot export “${name}”. Controls “${first.get(name)}” and “${core.id}” share this name. Rename “${core.id}” in the editor and export again.`);
        }
        first.set(name, core.id);
      }
      const children = control._children.Children?._children;
      if (children) visit(Object.values(children));
    }
  }
  visit(panel.controls ?? []);
}
