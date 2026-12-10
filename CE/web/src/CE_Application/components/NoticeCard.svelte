<script>
  /**
   * A notice over the canvas, as CanvasNotices stacks them in its bottom-left corner: a card, and
   * its × folds it to a chip that opens it again. What it says and what its buttons do are the
   * caller's (ScriptTrustBanner, SetEditBanner), as is whether it is folded: each opens itself
   * again when what it says changes.
   */
  import X from 'lucide-svelte/icons/x';

  let {
    class: className = '', tone = 'amber', folded = false, chip = '', chipTitle = '', icon: Icon = null,
    foldLabel = 'Hide this notice', foldTitle = '', onfold, onunfold, children,
  } = $props();
</script>

{#if folded}
  <aside class={['notice-card', 'card', 'folded', tone, className]} role="status">
    <button class="unfold" title={chipTitle} onclick={onunfold}>
      {#if Icon}<Icon size={14} aria-hidden="true" />{/if}{chip}
    </button>
  </aside>
{:else}
  <aside class={['notice-card', 'card', tone, className]} role="status">
    {@render children?.()}
    <button class="fold" aria-label={foldLabel} title={foldTitle || foldLabel} onclick={onfold}><X size={14} aria-hidden="true" /></button>
  </aside>
{/if}

<style>
  .notice-card { position: relative; box-sizing: border-box; width: 100%; display: flex; flex-direction: column;
    align-items: stretch; gap: 8px; padding: 12px 40px 12px 14px; border: 1px solid var(--edge);
    border-radius: 8px; background: var(--ground); color: var(--ink); font: 13px/1.4 sans-serif;
    box-shadow: 0 10px 28px rgba(0, 0, 0, 0.45); }
  .amber { --edge: #d4ac55; --ground: #30291d; --ink: #fff2d2; }
  .blue { --edge: #1477C0; --ground: #0E2A40; --ink: #D8ECFA; }

  .fold { position: absolute; top: 8px; right: 8px; display: grid; place-items: center;
    width: 24px; height: 24px; padding: 0; border: 0; border-radius: 4px; background: transparent;
    color: var(--ink); cursor: pointer; }
  .fold:hover, .fold:focus-visible { background: color-mix(in srgb, var(--ink) 12%, transparent); }

  .notice-card.folded { width: auto; padding: 0; border-radius: 999px; overflow: hidden; }
  .unfold { display: flex; align-items: center; gap: 6px; padding: 6px 12px; border: 0;
    background: transparent; color: var(--ink); font: 600 12px/1.2 sans-serif; cursor: pointer; }
  .unfold:hover, .unfold:focus-visible { background: color-mix(in srgb, var(--ink) 10%, transparent); }
</style>
