// panelModuleCost.js — what a panel's scripting surface weighs, per module and in total: the figure
// the panel's Export card shows (panels/PanelCardContent.svelte).
//
// It was part of panelApi.js, and the card is in the editor's start-up chunk, so the card brought the
// whole contract, and its reference text, into that chunk with it. It reads only the module registry
// (panelApiRuntime.js) and the measured table (moduleCost.generated.js), so it lives beside them.
// panelApi.js re-exports every name, so whatever imports them from there still can.

import { MODULE_COST, MODULE_COST_LANGUAGES } from './moduleCost.generated.js';
import { allModules, isExtensionModule, moduleById, panelModules } from './panelApiRuntime.js';

export { MODULE_COST, MODULE_COST_LANGUAGES };

/* -------------------------------------------------------------------- what a module costs */
// MODULE_COST is MEASURED from the preludes by tools/scripts/gen-script-modules.mjs, not asserted
// here — design doc §3. A cost key is a module id, the shared bucket "-", or a GROUP: the five
// component families share one indivisible stub block in the C++ preludes, so `ce.components`
// is billed once rather than split five ways.

/** What one installed extension's prelude weighs, summed over the languages it ships. */
export function extensionCost(ext, languages = MODULE_COST_LANGUAGES) {
  const prelude = ext?.prelude ?? {};
  let bytes = 0;
  for (const language of languages) {
    const src = prelude[language] ?? (language === 'webview' ? prelude.javascript : null);
    if (typeof src === 'string') bytes += src.length;
  }
  return bytes;
}

/** The cost key a module is billed under — itself, or the group that owns its bytes. */
export function costKeyFor(moduleId) {
  return costKeysFor(moduleId)[0] ?? null;
}

/**
 * EVERY cost key a module is charged against: its own, plus each ancestor group that carries
 * shared bytes.
 *
 * Before phase 7 a module had exactly one key, because the five component families shared one
 * indivisible stub block and were billed as the `ce.components` group. Generating the stub lists
 * split those bytes per family — so each family now has its own key AND still leans on a shared
 * `ce.components` region (the generic verb machinery every family goes through). Billing only the
 * most specific key would silently drop that region from every panel's total.
 *
 * A group is charged ONCE however many of its modules are enabled — that is what makes it a group.
 */
export function costKeysFor(moduleId) {
  const keys = [];
  if (MODULE_COST[moduleId]) keys.push(moduleId);
  // An extension carries its own prelude, so it is billed under its own id rather than looked up
  // in the generated table — which only knows about modules compiled into the app.
  else if (moduleById(moduleId) && isExtensionModule(moduleId)) return [moduleId];
  const parts = String(moduleId ?? '').split('.');
  for (let i = parts.length - 1; i >= 2; i--) {
    const group = parts.slice(0, i).join('.');
    if (MODULE_COST[group]) keys.push(group);
  }
  return keys;
}

/**
 * What this panel's scripting surface weighs, per module and in total.
 *
 * These are SOURCE bytes across the runtimes that carry a prelude, not a binary delta: Lua and
 * JavaScript are compiled into the player whether a panel uses them or not. The number is honest
 * about what the surface costs and is the figure the Export tab shows — beside the Python runtime,
 * which is the one that moves megabytes.
 */
export function panelModuleCost(panel, languages = MODULE_COST_LANGUAGES) {
  const { enabled } = panelModules(panel);
  const sum = (key) => languages.reduce((n, l) => n + (MODULE_COST[key]?.[l] ?? 0), 0);

  const billed = new Map();          // cost key -> the modules charged to it
  for (const id of enabled) {
    for (const key of costKeysFor(id)) {
      if (!billed.has(key)) billed.set(key, []);
      billed.get(key).push(id);
    }
  }

  const bytesFor = (key) => (isExtensionModule(key)
    ? extensionCost(moduleById(key), languages)
    : sum(key));

  const modules = [...billed.entries()]
    .map(([key, ids]) => ({ key, ids, bytes: bytesFor(key), extension: isExtensionModule(key) }))
    .sort((a, b) => b.bytes - a.bytes);

  return {
    languages: [...languages],
    modules,
    total: modules.reduce((n, m) => n + m.bytes, 0),
    shared: sum(COST_SHARED_KEY),
    // What declaring fewer modules would save: everything not enabled, billed the same way.
    unused: allModules()
      .map((m) => m.id)
      .filter((id) => !enabled.includes(id))
      .reduce((keys, id) => {
        for (const k of costKeysFor(id)) if (!billed.has(k)) keys.add(k);
        return keys;
      }, new Set()),
  };
}

/** The shared baseline every panel pays: host bindings, the event registry, the namespace block. */
export const COST_SHARED_KEY = '-';
