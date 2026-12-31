<script>
  /**
   * A plug-in's own settings in the dock: the starred ones first, then the ones last moved in
   * its window, then its first ones, three rows of them at most. All of them are in Params.
   */
  import { untrack } from 'svelte';
  import ParamBar from '../../components/controls/ParamBar.svelte';
  import ModulationTarget from '../ModulationTarget.svelte';
  import { dockParameterIds } from '../../utils/chainView.js';
  import {
    hostParameters, parameterControlKind, isBipolarParameter, setParameter, setParameterText, resetParameter,
    toggleParameterFavourite,
  } from '../../stores/instrumentHost.js';

  let { targetId, name = 'This plug-in', onstart = () => {}, onend = () => {} } = $props();

  let ready = $derived($hostParameters.partId === targetId);
  let shown = $state.raw([]);
  $effect.pre(() => {
    const next = !ready ? [] : dockParameterIds($hostParameters.parameters, $hostParameters.favourites,
                                                $hostParameters.touched, untrack(() => shown));
    untrack(() => { if (next.join('\n') !== shown.join('\n')) shown = next; });
  });
  let byId = $derived(new Map($hostParameters.parameters.map((p) => [p.id, p])));
  let rows = $derived(ready ? shown.map((id) => byId.get(id)).filter(Boolean) : []);

  const stepOf = (p) => Math.round(p.value * Math.max(1, p.numSteps - 1));
  const setStep = (p, step) => setParameter(targetId, p.id, step / Math.max(1, p.numSteps - 1));
</script>

{#if !ready}
  <p class="note">Reading the settings of {name}…</p>
{:else if rows.length === 0}
  <p class="note">{name} shares no settings with HoSTage. Open its own window to change it.</p>
{:else}
  <div class="grid" data-testid="chain-parameters">
    {#each rows as p (p.id)}
      {@const kind = parameterControlKind(p)}
      {@const starred = $hostParameters.favourites.includes(p.id)}
      <ModulationTarget {targetId} parameterId={p.id} label={p.name} enabled={p.automatable}>
        <div class="cell" role="group" aria-label={p.name}>
          <div class="name"><span title={p.name}>{p.name}</span>
            <button type="button" class="ctl star" class:on={starred} aria-pressed={starred}
                    aria-label={`Keep ${p.name} at the front`}
                    title={starred ? 'Starred: shown first for this plug-in, in every rack' : 'Star it: show it first for this plug-in, in every rack'}
                    onclick={() => toggleParameterFavourite(targetId, p.id)}>{starred ? '★' : '☆'}</button>
          </div>
          {#if kind === 'toggle'}
            <div class="choices" role="group" aria-label={p.name}>
              {#each ['Off', 'On'] as choice, i (choice)}
                <button type="button" class="ctl" aria-pressed={(p.value >= 0.5) === (i === 1)}
                        onclick={() => setParameter(targetId, p.id, i)}>{choice}</button>
              {/each}
            </div>
          {:else if kind === 'segments' && p.numSteps <= 4}
            <div class="choices" role="group" aria-label={p.name}>
              {#each p.valueTexts as choice, i (i)}
                <button type="button" class="ctl" aria-pressed={stepOf(p) === i} title={choice} onclick={() => setStep(p, i)}>{choice}</button>
              {/each}
            </div>
          {:else if kind === 'segments'}
            <select aria-label={p.name} value={stepOf(p)} onchange={(e) => setStep(p, Number(e.currentTarget.value))}>
              {#each p.valueTexts as choice, i (i)}<option value={i}>{choice}</option>{/each}
            </select>
          {:else}
            <ParamBar inside value={p.value} text={p.text} unit={p.label} label={p.name}
                      bipolar={isBipolarParameter(p)} steps={p.numSteps}
                      onstart={() => onstart(targetId, p.id)} onchange={(v) => setParameter(targetId, p.id, v)} {onend}
                      ontype={(t) => setParameterText(targetId, p.id, t)} onreset={() => resetParameter(targetId, p.id)} />
          {/if}
        </div>
      </ModulationTarget>
    {/each}
  </div>
{/if}

<style>
  /* Six across at most, fewer in a narrow dock. */
  .grid { display: grid; grid-template-columns: repeat(auto-fill, minmax(max(170px, calc((100% - 50px) / 6)), 1fr)); gap: 9px 10px; }
  .cell { display: flex; flex-direction: column; gap: 3px; min-width: 0; }
  .name { display: flex; align-items: center; justify-content: space-between; gap: 6px; height: 18px; font-size: 13px; color: var(--host-text-soft, #aab5be); }
  .name span { overflow: hidden; text-overflow: ellipsis; white-space: nowrap; }
  .star { flex: none; width: 22px; height: 18px; padding: 0; border: 0; background: none; font-size: 14px; line-height: 18px;
          color: var(--host-text-faint, #65717c); cursor: pointer; }
  .star:hover { color: var(--host-text, #d9e0e6); }
  .star.on { color: #e6b84c; }
  .choices { display: flex; height: 32px; box-sizing: border-box; padding: 2px; gap: 2px; border-radius: 4px;
             border: 1px solid var(--host-line, #3b4652); background: var(--host-field, #12171b); }
  .choices button { flex: 1; min-width: 0; padding: 0 4px; border: 0; border-radius: 3px; background: none; cursor: pointer;
                    overflow: hidden; text-overflow: ellipsis; white-space: nowrap;
                    font: 500 13px var(--host-font, sans-serif); color: var(--host-text-soft, #aab5be); }
  .choices button:hover { background: var(--host-surface-hover, #27323b); }
  .choices button[aria-pressed='true'] { background: var(--host-accent-surface, #243746); color: var(--host-accent-strong, #79b9ee);
                                         box-shadow: inset 0 0 0 1px var(--host-accent, #5b9bd5); }
  .cell select { height: 32px; width: 100%; font-size: 13px; }
  .note { margin: 0; font-size: 13px; color: var(--host-text-dim, #8d99a5); }
</style>
