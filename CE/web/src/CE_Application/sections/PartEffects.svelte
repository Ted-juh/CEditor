<script>
  /**
   * A part's effects on its rack row, in the order the sound goes through them. The Chain tab
   * shows them for the selected part only; this says it for every part at once.
   */
  import { setEffectBypassed } from '../stores/instrumentHost.js';

  let { effects = [], part = '', onopen = () => {}, onadd = () => {} } = $props();

  const state = (effect) => effect.unresolved ? 'missing' : effect.bypassed ? 'off' : 'on';
</script>

<span class="part-effects" class:none={!effects.length} role="group" aria-label={`Effects on ${part}`} data-testid="part-effects">
  {#if effects.length}<span class="heading">Effects</span>{/if}
  {#each effects as effect (effect.effectId)}
    {@const name = effect.pluginName || 'Effect'}
    <span class="effect" class:off={effect.bypassed} class:missing={effect.unresolved} data-testid="part-effect">
      <button type="button" class="ctl light" role="switch" aria-checked={!effect.bypassed} aria-label={`${name} on`}
              title={effect.bypassed ? 'Off: click to switch it on' : 'On: click to switch it off'}
              onclick={() => setEffectBypassed(effect.effectId, !effect.bypassed)}><i></i></button>
      <button type="button" class="ctl name" title={`${name} (${state(effect)}): open its settings in the dock`}
              onclick={() => onopen(effect.effectId)}>{name}</button>
    </span>
  {/each}
  <button type="button" class="ctl add" title={`Add an effect to ${part}`} data-testid="part-add-effect"
          onclick={onadd}>{effects.length ? '+' : '+ Effect'}</button>
</span>

<style>
  .part-effects { flex: 1 1 260px; min-width: 0; display: flex; flex-wrap: wrap; align-items: center; gap: 6px; }
  .heading { font-size: 12px; color: var(--skin-label, #96a2ad); margin-right: 2px; }
  .ctl { margin: 0; padding: 0; min-width: 0; min-height: 0; border: 0; background: none; color: inherit; font: inherit; cursor: pointer; }
  .effect { display: inline-flex; align-items: stretch; height: 30px; box-sizing: border-box; max-width: 180px; min-width: 0;
            border: 1px solid var(--host-line, #35404a); border-radius: 5px; background: var(--host-surface-raised, #202830); }
  .effect:hover { border-color: var(--host-accent-strong, #79b9ee); }
  .light { flex: none; width: 26px; display: grid; place-items: center; }
  .light i { width: 9px; height: 9px; box-sizing: border-box; border-radius: 50%; border: 2px solid var(--host-text-faint, #65717c); }
  .light[aria-checked='true'] i { border: 0; background: var(--host-active, #58a879); }
  .name { padding: 0 10px 0 0; font-size: 13px; color: var(--skin-text, #d6dbe0); overflow: hidden; text-overflow: ellipsis; white-space: nowrap; }
  .effect.off { border-style: dashed; background: none; }
  .effect.off .name { color: var(--host-text-faint, #7d8894); }
  .effect.missing, .effect.missing .name { border-color: var(--host-danger, #c65b5b); color: var(--host-danger, #e08080); }
  .add { height: 30px; min-width: 30px; padding: 0 8px; font-size: 13px; border: 1px dashed var(--host-line-strong, #56626e); border-radius: 5px; color: var(--host-text-soft, #aab5be); }
  .none .add { padding: 0 12px; }
  .add:hover { border-color: var(--host-accent-strong, #79b9ee); color: var(--host-accent-strong, #79b9ee); }
  .ctl:focus-visible { outline: 2px solid var(--host-accent-strong, #79b9ee); outline-offset: -2px; }
</style>
