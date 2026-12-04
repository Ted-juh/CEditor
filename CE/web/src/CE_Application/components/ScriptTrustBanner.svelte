<script module>
  import { writable } from 'svelte/store';
  // How many canvases show the notice as a card. While one does, the window's row stays empty: the
  // notice is said once, where the panel is.
  const cards = writable(0);
</script>

<script>
  /**
   * "Scripts are paused": a panel's scripts wait until someone trusts them (scripting/scriptTrust.js).
   *
   * On the panel canvas, editing or in Preview, the notice is a card over the canvas's bottom-left
   * corner (placement="card", mounted by EditorCanvas). It was a row of the window: the canvas was
   * that much shorter while scripts were paused, and enabling them took the row away, so the canvas
   * grew, centred the panel again and moved it 26 pixels under the pointer that had just pressed
   * Enable. A card covers a corner of the canvas instead, and enabling moves nothing.
   *
   * Everywhere else, the Script tab's Behavior Designer above all, it stays the row of App.svelte's
   * grid (placement="row"). It once floated over the bottom of the whole window, over the
   * designer's footer and its Save file button, so typed code could not be saved until it was
   * trusted. The card is not over the designer: the designer is a tab of its own, and the canvas
   * that holds the card is not on screen while it is.
   *
   * The card's × folds it to a chip that says the scripts are still paused and opens it again. It
   * opens by itself when what it says changes: another panel, or new code to trust.
   */
  import { onMount } from 'svelte';
  import X from 'lucide-svelte/icons/x';
  import Pause from 'lucide-svelte/icons/circle-pause';
  import { scriptExecutionStatus } from '../scripting/scriptTrust.js';
  import { approveCurrentPanelScripts } from '../scripting/panelRuntime.js';

  let { placement = 'row', rulers = false } = $props();
  const card = $derived(placement === 'card');

  let allowNative = $state(false);
  // The status it was folded on. The runtime writes a new status only when what it says changes.
  // Raw: a proxied copy would never be the status it was taken from.
  let foldedOn = $state.raw(null);
  const status = $derived($scriptExecutionStatus);
  const folded = $derived(card && foldedOn !== null && foldedOn === status);
  const shown = $derived(status.blocked && (card || $cards === 0));

  $effect(() => { if (!status.blocked) allowNative = false; });

  onMount(() => {
    if (placement !== 'card') return;
    cards.update((n) => n + 1);
    return () => cards.update((n) => n - 1);
  });
</script>

{#if shown}
  {#if folded}
    <aside class="script-trust card folded" class:rulers role="status">
      <button class="unfold" title="Scripts are paused in {status.name || 'this panel'}. Show the notice to enable them."
        onclick={() => { foldedOn = null; }}><Pause size={14} aria-hidden="true" /> Scripts paused</button>
    </aside>
  {:else}
    <aside class="script-trust" class:card class:rulers role="status">
      <strong>Scripts are paused in {status.name || 'this panel'}.</strong>
      <span>Only enable code from an author you trust. Scripts can control MIDI. Changes to code require approval again.
        {#if status.hasNative}
          <label><input type="checkbox" bind:checked={allowNative} /> Also allow Python and native-code exports for this session. This code can access files and run programs; it is not sandboxed.</label>
        {/if}
      </span>
      <button class="enable" disabled={status.nativeRequired && !allowNative}
        onclick={() => approveCurrentPanelScripts(undefined, { allowNative })}>Enable scripts for this session</button>
      {#if card}
        <button class="fold" aria-label="Hide this notice" title="Hide this notice. The scripts stay paused; the chip it leaves opens it again."
          onclick={() => { foldedOn = status; }}><X size={14} aria-hidden="true" /></button>
      {/if}
    </aside>
  {/if}
{/if}

<style>
  /* The row: laid out in App.svelte's `trust` row, above the status bar. */
  .script-trust { display: flex; align-items: center; gap: 14px; padding: 8px 16px;
    border-top: 1px solid #d4ac55; background: #30291d; color: #fff2d2; font: 13px/1.4 sans-serif; }
  span { flex: 1; } .enable { flex-shrink: 0; padding: 8px 12px; cursor: pointer; }
  label { display: block; margin-top: 6px; } .enable:disabled { opacity: 0.5; cursor: default; }

  /* The card: over the canvas, in the corner clear of the toasts (bottom right) and of the
     horizontal scrollbar, inside the vertical ruler when the rulers show. */
  .card { position: absolute; left: 16px; bottom: 24px; z-index: 25; box-sizing: border-box;
    width: min(420px, calc(100% - 32px)); flex-direction: column; align-items: stretch; gap: 8px;
    padding: 12px 40px 12px 14px; border: 1px solid #d4ac55; border-radius: 8px;
    box-shadow: 0 10px 28px rgba(0, 0, 0, 0.45); }
  .card.rulers { left: 36px; width: min(420px, calc(100% - 52px)); }
  .card span { flex: none; } .card .enable { align-self: flex-end; }
  .fold { position: absolute; top: 8px; right: 8px; display: grid; place-items: center;
    width: 24px; height: 24px; padding: 0; border: 0; border-radius: 4px; background: transparent;
    color: #fff2d2; cursor: pointer; }
  .fold:hover, .fold:focus-visible { background: rgba(255, 242, 210, 0.12); }

  .card.folded { width: auto; padding: 0; border-radius: 999px; overflow: hidden; }
  .unfold { display: flex; align-items: center; gap: 6px; padding: 6px 12px; border: 0;
    background: transparent; color: #fff2d2; font: 600 12px/1.2 sans-serif; cursor: pointer; }
  .unfold:hover, .unfold:focus-visible { background: rgba(255, 242, 210, 0.1); }
</style>
