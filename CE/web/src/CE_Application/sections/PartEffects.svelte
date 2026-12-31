<script>
  /**
   * A part's effects on the rack: a card each, under its instrument, on the line the sound
   * takes. The dock's Chain tab has their settings; this shows for every part at once
   * which effects there are, and is the way to those settings.
   */
  import PluginTile from './PluginTile.svelte';
  import { setEffectBypassed } from '../stores/instrumentHost.js';

  let { effects = [], part = '', selected = '', onopen = () => {}, onadd = () => {}, ...rest } = $props();

  // One row as long as the cards fit at their narrowest; past that the line runs on in a row
  // below, and is drawn turning back to its start, so that it still reads as one path.
  const INDENT = 56, LINE = 24, NARROWEST = 176, ADD = LINE + 34;
  let width = $state(0);
  let perRow = $derived(width ? Math.max(1, Math.floor((width - INDENT - ADD) / (NARROWEST + LINE))) : effects.length);
  let rows = $derived(Array.from({ length: Math.max(1, Math.ceil(effects.length / Math.max(1, perRow))) },
    (_, i) => effects.slice(i * perRow, (i + 1) * perRow)));
  let card = $derived(rows.length > 1 ? Math.floor((width - INDENT - ADD) / perRow) - LINE : 0);   // 0: as wide as it likes
</script>

{#snippet line()}<span class="line" aria-hidden="true"></span>{/snippet}

{#snippet one(effect)}
  {@const name = effect.pluginName || 'Effect'}
  <div class="effect" class:off={effect.bypassed} class:missing={effect.unresolved} style:flex={card ? `0 0 ${card}px` : undefined}
       class:selected={selected === effect.effectId} data-testid="part-effect">
    <button type="button" class="ctl open" aria-pressed={selected === effect.effectId}
            title={`${name}${effect.unresolved ? ' (missing)' : effect.bypassed ? ' (off)' : ''}: show its settings in the dock`}
            onclick={() => onopen(effect.effectId)}>
      <span class="face"><PluginTile ceId={effect.pluginCeId} {name} vendor={effect.pluginVendor} fill /></span>
      <span class="name">{name}</span>
    </button>
    <button type="button" class="ctl light" role="switch" aria-checked={!effect.bypassed} aria-label={`${name} on`}
            title={effect.bypassed ? 'Off: click to switch it on' : 'On: click to switch it off'}
            onclick={() => setEffectBypassed(effect.effectId, !effect.bypassed)}><i></i></button>
  </div>
{/snippet}

<div class="part-effects" class:none={!effects.length} role="group" aria-label={`Effects on ${part}`} data-testid="part-effects"
     bind:clientWidth={width} {...rest}>
  {#each rows as row, index (index)}
    {#if index}<span class="turn" aria-hidden="true" style:width={`${perRow * (card + LINE) + LINE / 2}px`}></span>{/if}
    <div class="row">
      {#each row as effect (effect.effectId)}{@render line()}{@render one(effect)}{/each}
      {#if index < rows.length - 1}
        <span class="down" aria-hidden="true"></span>
      {:else}
        {@render line()}
        <button type="button" class="ctl add" title={`Add an effect to ${part}`} aria-label={`Add an effect to ${part}`}
                data-testid="part-add-effect" onclick={onadd}>+</button>
      {/if}
    </div>
  {/each}
</div>

<style>
  /* Under the instrument, indented, and joined to it by the line the sound takes. A part without
     effects has only a smaller + there: beside the card it made that card narrower than the rest,
     and its buttons no longer stood in line with theirs. */
  .part-effects { flex: 1 1 100%; min-width: 0; }
  .row { display: flex; align-items: center; position: relative; }
  .row { padding-left: 56px; }
  .row::before { content: ''; position: absolute; left: 56px; top: -6px; height: calc(50% + 7px);
    border-left: 2px solid var(--host-line-strong, #56626e); }
  /* The end of a full row goes down, back to the left, and into the next one. */
  .down { align-self: stretch; flex: none; width: 12px; margin-top: 23px; border: solid var(--host-line-strong, #56626e); border-width: 2px 2px 0 0; box-sizing: border-box; }
  .turn { display: block; height: 14px; margin-left: 56px; box-sizing: border-box; border-right: 2px solid var(--host-line-strong, #56626e);
          background: linear-gradient(var(--host-line-strong, #56626e), var(--host-line-strong, #56626e)) 0 7px / 100% 2px no-repeat;
          clip-path: polygon(0 0, 100% 0, 100% 9px, 0 9px); }
  .line { flex: none; width: 24px; height: 2px; background: var(--host-line-strong, #56626e); }
  .ctl { margin: 0; padding: 0; min-width: 0; min-height: 0; border: 0; background: none; color: inherit; font: inherit; cursor: pointer; }
  .effect { position: relative; flex: 0 1 200px; min-width: 0; height: 48px; box-sizing: border-box; display: flex;
            border: 1px solid var(--skin-grid, #2c343d); border-radius: 5px; background: var(--skin-raised, #1c2126); }
  .effect:hover { border-color: var(--host-accent-strong, #79b9ee); }
  .effect.selected { border-color: var(--skin-primary, #67abe3); box-shadow: inset 0 0 0 1px var(--skin-primary, #3d81c4); }
  .open { flex: 1; display: flex; align-items: center; gap: 9px; padding: 4px 10px 4px 30px; text-align: left; }
  .face { position: relative; flex: none; width: 48px; height: 36px; overflow: hidden; border-radius: 4px; }
  .name { flex: 1; min-width: 0; font-size: 13px; font-weight: 600; color: var(--skin-text, #d6dbe0);
          overflow: hidden; text-overflow: ellipsis; white-space: nowrap; }
  .light { position: absolute; left: 0; top: 0; bottom: 0; width: 30px; display: grid; place-items: center; }
  .light i { width: 10px; height: 10px; box-sizing: border-box; border-radius: 50%; border: 2px solid var(--host-text-faint, #65717c); }
  .light[aria-checked='true'] i { border: 0; background: var(--host-active, #58a879); box-shadow: 0 0 5px var(--host-active, #58a879); }
  .effect.off { border-style: dashed; }
  .effect.off .face { opacity: 0.35; }
  .effect.off .name { color: var(--host-text-faint, #7d8894); font-weight: 400; }
  .effect.missing { border-color: var(--host-danger-line, #7a4a4a); }
  .effect.missing .name { color: var(--host-danger, #e8b5b5); }
  .add { flex: none; width: 34px; height: 34px; border: 1px dashed var(--host-line-strong, #56626e); border-radius: 50%;
         font-size: 19px; line-height: 1; color: var(--host-text-soft, #aab5be); }
  .none .add { width: 26px; height: 26px; font-size: 16px; }
  .add:hover { border-color: var(--host-accent-strong, #79b9ee); color: var(--host-accent-strong, #79b9ee); }
  .ctl:focus-visible { outline: 2px solid var(--host-accent-strong, #79b9ee); outline-offset: -2px; }
</style>
