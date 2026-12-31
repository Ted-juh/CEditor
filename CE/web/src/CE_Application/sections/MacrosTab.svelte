<script>
  /**
   * The Macros tab: one knob that moves several settings together. A row of macros, and below it
   * the one you clicked: where it stands, and how far it moves each of its settings.
   */
  import HostConfirmButton from './HostConfirmButton.svelte';
  import MacroTargetBand from './MacroTargetBand.svelte';
  import ParamBar from '../components/controls/ParamBar.svelte';
  import {
    hostState, addMacro, removeMacro, renameMacro, setMacroValue, removeMacroTarget, setMacroTargetOptions,
    startMacroLearn, rangeCommand,
  } from '../stores/instrumentHost.js';

  let { selected = $bindable('') } = $props();
  let macros = $derived($hostState.rack.macros);
  let macro = $derived(macros.find((m) => m.macroId === selected) ?? macros[0] ?? null);
  const percent = (v) => `${Math.round(v * 100)}%`;

  let turned = null;             // where the knob was last sent, before the host answers

  // A macro just added is the one you want to set.
  let known = null;
  $effect(() => {
    const ids = macros.map((m) => m.macroId);
    const added = known ? ids.filter((id) => !known.includes(id)) : [];
    known = ids;
    if (added.length === 1) selected = added[0];
  });
</script>

<div class="macros" data-testid="host-macros">
  <nav aria-label="Macros">
    {#each macros as m (m.macroId)}
      <button type="button" class="ctl block" aria-pressed={macro?.macroId === m.macroId} onclick={() => (selected = m.macroId)}>
        {m.name} <span>{percent(m.value)}</span></button>
    {/each}
    <button type="button" class="ctl add" title="Add a macro" aria-label="Add a macro" data-testid="host-add-macro" onclick={() => addMacro()}>+</button>
    <span class="space"></span>
    {#if !$hostState.macroLearning}
      <button type="button" disabled={$hostState.stageLocked} title="Move the settings you want; a new macro is made that moves them the same way"
              onclick={startMacroLearn}>Learn a new macro</button>
    {/if}
  </nav>

  {#if macro}
    <header>
      <input type="text" value={macro.name} aria-label="Macro name" title="Rename this macro" onfocus={(e) => e.currentTarget.select()}
             onchange={(e) => renameMacro(macro.macroId, e.currentTarget.value)} />
      <small>Now</small>
      {#key macro.macroId}
        <div class="now"><ParamBar inside value={macro.value} text={percent(macro.value)} label={macro.name} testid="macro-value"
                  onchange={(v) => { turned = v; setMacroValue(macro.macroId, v); }} onend={() => setMacroValue(macro.macroId, turned ?? macro.value, true)}
                  onreset={() => setMacroValue(macro.macroId, 0, true)}
                  ontype={(t) => { const v = parseFloat(t); if (Number.isFinite(v)) setMacroValue(macro.macroId, Math.max(0, Math.min(1, v / 100)), true); }} /></div>
      {/key}
      <span class="space"></span>
      <HostConfirmButton identity={macro.macroId} title="Remove this macro" onclick={() => removeMacro(macro.macroId)}>Remove</HostConfirmButton>
    </header>
    {#if macro.targets.length}
      <p>This one knob moves these settings together. Drag the ends to set how far each one goes.</p>
      <div class="targets">
        {#each macro.targets as target (target.targetId + target.parameterId)}
          <div class="target" class:missing={!target.resolved}
               title={target.resolved ? undefined : 'The plug-in this belonged to is no longer there'}>
            <span class="name">{target.displayName} <i>· {target.targetName || 'missing'}</i></span>
            <MacroTargetBand {target} position={macro.value}
                             onset={(fields) => setMacroTargetOptions(macro.macroId, target.targetId, target.parameterId, fields)} />
            <button type="button" disabled={!target.resolved} title="Set both ends by moving the setting itself"
                    onclick={() => rangeCommand('startRangeCapture', { macroId: macro.macroId, targetId: target.targetId, parameterId: target.parameterId })}>Show the range</button>
            <HostConfirmButton identity={JSON.stringify([macro.macroId, target.targetId, target.parameterId])} title="Take this setting out of the macro"
                    aria-label={`Take ${target.displayName} out of ${macro.name}`}
                    onclick={() => removeMacroTarget(macro.macroId, target.targetId, target.parameterId)}>×</HostConfirmButton>
          </div>
        {/each}
      </div>
    {:else}
      <p>It moves nothing yet. Open a plug-in's settings in <b>Params</b> and click <b>M+</b> beside each one this macro should move.</p>
    {/if}
  {:else}
    <p>A macro is one knob that moves several settings at once. Click <b>+</b> to make one, or <b>Learn a new macro</b> and move the settings you want.</p>
  {/if}
</div>

<style>
  .macros { display: flex; flex-direction: column; min-width: 0; font-size: 14px; }
  nav { display: flex; align-items: center; gap: 8px; overflow-x: auto; padding-bottom: 11px; border-bottom: 1px solid var(--host-line-soft, #2c353e); }
  .space { flex: 1; min-width: 14px; }
  .block { flex: none; height: 44px; padding: 0 14px; border: 1px solid var(--host-line, #3b4652); border-radius: 6px; cursor: pointer;
           background: var(--host-surface-raised, #20272e); font: 500 14px var(--host-font, sans-serif); color: var(--host-text, #d9e0e6); }
  .block:hover { border-color: var(--host-line-strong, #526170); }
  .block span { margin-left: 4px; font-size: 13px; font-weight: 400; color: var(--host-text-dim, #8d99a5); }
  .block[aria-pressed='true'] { border-color: var(--host-accent-strong, #79b9ee); background: var(--host-accent-surface, #243746);
                                box-shadow: inset 0 0 0 1px var(--host-accent-strong, #79b9ee); }
  .add { flex: none; width: 34px; height: 34px; padding: 0; border: 1px dashed var(--host-line-strong, #56626e); border-radius: 50%; background: none;
         font-size: 19px; line-height: 1; color: var(--host-text-soft, #aab5be); cursor: pointer; }
  .add:hover { border-color: var(--host-accent-strong, #79b9ee); color: var(--host-accent-strong, #79b9ee); }
  header { display: flex; align-items: center; flex-wrap: wrap; gap: 8px; padding: 10px 0; }
  header input { width: 180px; height: 32px; box-sizing: border-box; font-size: 15px; font-weight: 600; }
  small { margin-left: 8px; font-size: 12px; color: var(--host-text-dim, #8d99a5); }
  .now { width: 260px; }
  p { margin: 0 0 8px; font-size: 13px; color: var(--host-text-dim, #8d99a5); }
  nav + p { margin-top: 12px; }
  /* A macro can move any number of settings: the list scrolls, the dock does not. */
  .targets { display: grid; grid-template-columns: repeat(auto-fill, minmax(min(100%, 640px), 1fr)); gap: 6px 24px; max-height: 220px; overflow-y: auto; }
  .target { display: flex; align-items: center; gap: 10px; min-height: 34px; min-width: 0; font-size: 13px; }
  .name { flex: 0 0 200px; min-width: 0; overflow: hidden; text-overflow: ellipsis; white-space: nowrap; }
  .name i { font-style: normal; color: var(--host-text-dim, #8d99a5); }
  .target.missing .name { color: var(--host-danger, #d98c8c); }
</style>
