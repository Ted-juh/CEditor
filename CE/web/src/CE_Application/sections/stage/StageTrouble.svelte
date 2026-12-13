<script>
  /**
   * The one thing wrong right now, with the fix on it: silence the part a stuck note is on
   * rather than everything, reload the plug-in that stopped or leave it off. Anything else wrong
   * is counted beside it. Hiding a notice keeps it hidden until it changes.
   *
   * Its row of the stage is kept whether anything is wrong or not, and is the same height whatever
   * the trouble says. It was a row only while there was trouble, sized by what it said, so trouble
   * coming, going or changing moved the hero, the controls and the rig down or up under a
   * performer's hands. The owner chose a reserved row over a layer, which would cover part of the
   * stage while it showed. So the row says quietly that nothing is reported when nothing is, the
   * trouble's words are cut to fit (the whole of them in its tooltip), and its fixes scroll
   * sideways rather than wrap. A narrow stage gives it two lines, the fixes on the second: a
   * different height for a different width, never for different trouble.
   */
  import { hostPanic, retryFailedProcessor, dismissFailoverEvent } from '../../stores/instrumentHost.js';

  let { troubles = [] } = $props();
  let hidden = $state(new Set());
  const shown = $derived(troubles.filter((t) => !hidden.has(`${t.key}|${t.title}`)));
  const first = $derived(shown[0] ?? null);
  const hiddenCount = $derived(troubles.length - shown.length);

  function act(action) {
    if (action.kind === 'panicPart') hostPanic(action.partId);
    else if (action.kind === 'panic') hostPanic();
    else if (action.kind === 'retry') retryFailedProcessor(action.targetId);
    else if (action.kind === 'dismiss') dismissFailoverEvent(action.targetId);
  }
  const hide = (trouble) => (hidden = new Set([...hidden, `${trouble.key}|${trouble.title}`]));
</script>

<div class="trouble-slot" data-testid="stage-trouble-slot">
  {#if first}
    <div class="trouble" class:urgent={first.severity >= 3} role="alert" data-testid="stage-trouble"
         title="{first.title}. {first.text}">
      <strong>{first.title}</strong>
      <span class="text">{first.text}</span>
      {#if shown.length > 1}<span class="more">and {shown.length - 1} more</span>{/if}
      <span class="actions">
        {#each first.actions as action (action.label)}
          <button type="button" class="ctl fix" class:primary={action.kind !== 'dismiss'} data-testid="stage-trouble-fix"
                  onclick={() => act(action)}>{action.label}</button>
        {/each}
        <button type="button" class="ctl fix" data-testid="stage-trouble-hide" onclick={() => hide(first)}>Hide</button>
      </span>
    </div>
  {:else}
    <div class="trouble clear" data-testid="stage-trouble-clear">
      <span class="dot" aria-hidden="true"></span>
      <span class="text">No trouble reported{hiddenCount ? ` · ${hiddenCount} hidden` : ''}</span>
    </div>
  {/if}
</div>

<style>
  /* The row's height is the slot's, never the trouble's. */
  .trouble-slot { height: 64px; min-width: 0; container: trouble / inline-size; }
  .trouble { box-sizing: border-box; height: 100%; display: flex; align-items: center; gap: 14px; flex-wrap: nowrap;
             padding: 8px 14px; border-radius: 10px; overflow: hidden;
             background: var(--stage-warn-surface); border: 2px solid var(--stage-warn); }
  .trouble.urgent { border-color: var(--stage-panic); }
  strong { flex: 0 1 auto; max-width: 40%; min-width: 0; overflow: hidden; text-overflow: ellipsis; white-space: nowrap;
           font-size: 18px; color: var(--stage-warn-text); }
  .text { flex: 1 1 0; min-width: 0; font-size: 14px; line-height: 1.3; color: var(--stage-text);
          display: -webkit-box; -webkit-box-orient: vertical; -webkit-line-clamp: 2; line-clamp: 2; overflow: hidden; }
  .actions { flex: 0 1 auto; min-width: 0; display: flex; gap: 8px; overflow-x: auto; scrollbar-width: thin; }
  button.fix { flex: none; white-space: nowrap; font: 700 14px var(--stage-font); padding: 8px 14px; border-radius: 7px; cursor: pointer;
               background: var(--stage-raised); color: var(--stage-text); border: 1px solid var(--stage-line-strong); }
  button.fix.primary { background: var(--stage-panic); border-color: var(--stage-panic); color: #fff; }
  button.fix:focus-visible { outline: 2px solid var(--stage-next); outline-offset: -2px; }
  .more { flex: none; font: 12px var(--stage-mono); color: var(--stage-dim); }

  /* Nothing wrong: the same box, quiet. */
  .trouble.clear { gap: 10px; background: var(--stage-panel); border: 1px solid var(--stage-line-soft); }
  .trouble.clear .text { flex: 1 1 auto; color: var(--stage-dim); font-size: 13px; -webkit-line-clamp: 1; line-clamp: 1; }
  .dot { flex: none; width: 8px; height: 8px; border-radius: 50%; background: var(--stage-live); opacity: 0.7; }

  /* Narrow: two lines, the words on the first and the fixes on the second. */
  @container trouble (max-width: 720px) {
    .trouble { flex-wrap: wrap; align-content: center; row-gap: 6px; }
    .text { -webkit-line-clamp: 1; line-clamp: 1; }
    .actions { flex: 1 0 100%; }
  }
  @media (max-width: 760px) { .trouble-slot { height: 100px; } }
</style>
