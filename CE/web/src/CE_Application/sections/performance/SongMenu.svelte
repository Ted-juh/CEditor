<script>
  /** A right-click menu. `menu` is { x, y, items: [{ label, keys?, run, disabled? } | null] }, null for none; a null item is a line. */
  import { floating } from '../../utils/floatingUi.js';

  let { menu = $bindable(null) } = $props();
  let element = $state(null);
  $effect(() => { element?.querySelector('button:not(:disabled)')?.focus({ preventScroll: true }); });
  function pick(item) { menu = null; item.run(); }
  function keys(event) {
    const by = { ArrowDown: 1, ArrowUp: -1 }[event.key];
    if (by) {
      const all = [...element.querySelectorAll('button:not(:disabled)')];
      all[(all.indexOf(document.activeElement) + by + all.length) % all.length]?.focus();
    } else if (event.key === 'Escape' || event.key === 'Tab') menu = null;
    else if (event.key !== 'Enter' && event.key !== ' ') return;
    if (by || event.key === 'Escape') event.preventDefault();
    event.stopPropagation();
  }
</script>

<svelte:window onpointerdown={(e) => { if (menu && !element?.contains(e.target)) menu = null; }} onblur={() => (menu = null)} />

{#if menu}
  <div class="menu" role="menu" tabindex="-1" bind:this={element} onkeydown={keys} data-testid="song-menu"
       use:floating={{ anchor: { x: menu.x, y: menu.y }, placement: 'bottom-start', fallbackPlacements: ['bottom-end', 'top-start', 'top-end'] }}>
    {#each menu.items as item, i (i)}
      {#if item}
        <button type="button" role="menuitem" disabled={item.disabled} onclick={() => pick(item)}><span>{item.label}</span><small>{item.keys ?? ''}</small></button>
      {:else}<hr />{/if}
    {/each}
  </div>
{/if}

<style>
  .menu { position: fixed; z-index: 400; min-width: 270px; padding: 5px 0; display: flex; flex-direction: column; background: var(--skin-card, #1a2128);
          border: 1px solid #4a5864; border-radius: 6px; box-shadow: 0 10px 30px rgb(0 0 0 / .6); }
  :global(.host-workspace.host-workspace.host-workspace) .menu button { display: flex; justify-content: space-between; gap: 32px; height: 32px; padding: 0 14px; align-items: center;
          border: 0; border-radius: 0; background: none; font-size: 14px; text-align: left; }
  :global(.host-workspace.host-workspace.host-workspace) .menu button:is(:hover, :focus-visible):not(:disabled) { background: var(--host-accent-surface, #243746); outline: 0; }
  button:disabled { opacity: .4; }
  small { font-size: 12px; color: var(--skin-label, #98a4ae); }
  hr { width: 100%; margin: 4px 0; border: 0; border-top: 1px solid #34404b; }
</style>
