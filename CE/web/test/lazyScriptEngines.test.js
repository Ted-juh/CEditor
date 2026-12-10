// The script sandbox and the C++, C# and Java interpreters load when a script needs them, not with
// the runtime (scripting/scriptSandbox.js, panelRuntime.js getHandlers). They were 233 kB of the
// chunk the player parses at every start, for every panel, scripts or none. Held here: nothing runs
// before the sandbox is there, and a script in each language still runs, loading what it needs.
// test/runtimeTables.test.js holds the player's imports clear of them; browser-checks/playerKeys.mjs
// runs a script in each language on a built page.
import test from 'node:test';
import assert from 'node:assert/strict';
import { setTimeout } from 'node:timers/promises';
import { get } from 'svelte/store';
import { evaluatePanelSource } from '../src/CE_Application/scripting/scriptSandbox.js';
import { panels, activePanelId, activeEditorTab } from '../src/CE_Application/stores/panels.js';
import { scriptTrace, clearScriptTrace } from '../src/CE_Application/stores/scriptConsole.js';
import { initPanelRuntime, approveCurrentPanelScripts, runScript } from '../src/CE_Application/scripting/panelRuntime.js';

test('before any script runs, nothing is evaluated outside the sandbox', () => {
  // The engine's own message, as it gave before its interpreter loaded.
  assert.throws(() => evaluatePanelSource('function probe() {}', {}, ['probe']), /has not finished loading/);
});

const SOURCES = {
  javascript: `function onClick() { log('ran in javascript'); }`,
  cpp: `void onClick(Ctx ctx, Event e) { ctx.log("ran in cpp"); }`,
  csharp: `public static class Panel { public static void OnClick(dynamic ctx, dynamic e) { ctx.Log("ran in csharp"); } }`,
  java: `public class Panel { public static void onClick(Ctx ctx, Event e) { ctx.log("ran in java"); } }`,
};

test('a script in each language runs, loading its interpreter and the sandbox as it starts', async () => {
  const scripts = Object.entries(SOURCES).map(([language, source]) => ({
    id: `lazy-${language}`, name: language, language, source, scope: 'panel', event: 'onClick', enabled: true,
  }));
  const panel = { id: 'lazy-engines', name: 'Lazy engines', controls: [], scripts };
  panels.set([panel]); activePanelId.set(panel.id); activeEditorTab.set({ type: 'panel', id: panel.id });
  initPanelRuntime();
  approveCurrentPanelScripts();
  clearScriptTrace();
  for (const script of scripts) await runScript(script, 'onClick');
  await setTimeout(20);
  const said = get(scriptTrace).map((entry) => entry.message);
  for (const language of Object.keys(SOURCES)) {
    assert.ok(said.some((message) => message.includes(`ran in ${language}`)), `${language}: ${JSON.stringify(said)}`);
  }
  // And the sandbox is there now, for whatever evaluates next.
  assert.deepEqual(Object.keys(evaluatePanelSource('function probe() { return 1; }', {}, ['probe'])), ['probe']);
  panels.set([]); activePanelId.set(null);
});
