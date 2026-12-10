// The script sandbox, loaded when the first script runs (the sandbox itself: scriptSandboxEngine.js).
//
// Two libraries make it: SES, whose lockdown() seals the page's built-ins before any panel language
// runs, and QuickJS, the bounded engine JavaScript and TypeScript run in (boundedJavascript.js). They
// were imported with the runtime, so the player and the editor parsed them at every start, for every
// panel, whether it had a script or not: 136 kB of the chunk they share. Now nothing loads them until ensureScriptSandbox(), which
// the runtime awaits before a script of any language is read (panelRuntime.js handlersFor): it loads
// them and seals the page, in that order, so no script runs on an unsealed page any more than it did.
//
// evaluatePanelSource is only ever called after that. Called before, it throws, as the engine always
// has before its interpreter loaded, rather than run anything outside the sandbox.
// disposeJavascriptSandboxes has nothing to dispose before it.

let engine = null;
let loading = null;

function load() {
  loading ??= import('./scriptSandboxEngine.js').then(
    (module) => (engine = module),
    (error) => { loading = null; throw error; },
  );
  return loading;
}

export async function initialiseJavascriptSandbox() {
  await (await load()).initialiseJavascriptSandbox();
}

export async function ensureScriptSandbox() {
  await (await load()).ensureScriptSandbox();
}

/** Each script has its own globals; only the panel API is endowed. */
export function evaluatePanelSource(source, api, names, options) {
  // The message the engine itself gives when its interpreter is not loaded (boundedJavascript.js).
  if (!engine) throw Error('Script interpreter has not finished loading');
  return engine.evaluatePanelSource(source, api, names, options);
}

export function disposeJavascriptSandboxes(owner) {
  engine?.disposeJavascriptSandboxes(owner);
}
