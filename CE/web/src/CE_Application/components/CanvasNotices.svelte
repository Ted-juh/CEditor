<script>
  /**
   * The notices about the open panel, over the canvas's bottom-left corner: "Scripts are paused"
   * and "Editing a set's control" (Edit on Panel), one above the other when both show.
   *
   * Each was a row of the window, above the status bar. The canvas was that much shorter while one
   * showed and centred the panel in what was left, so the panel moved when a notice came and went:
   * 26 pixels under the pointer that had just pressed Enable scripts. Over the canvas they move
   * nothing. The corner is clear of the script toasts (bottom right) and of the horizontal
   * scrollbar, and inside the vertical ruler when the rulers show.
   *
   * EditorCanvas mounts this over the panel only, never over the Behavior Designer, which is a tab of
   * its own: a notice once fixed over the window covered its Save file. Where no canvas shows the
   * panel, each notice is still its row of App.svelte's grid.
   */
  import ScriptTrustBanner from './ScriptTrustBanner.svelte';
  import SetEditBanner from '../layout/SetEditBanner.svelte';

  let { rulers = false } = $props();
</script>

<div class="canvas-notices" class:rulers>
  <ScriptTrustBanner placement="card" />
  <SetEditBanner placement="card" />
</div>

<style>
  /* Nothing of its own to click: the gap between two cards, and the box with none, are the canvas's. */
  .canvas-notices { position: absolute; left: 16px; bottom: 24px; z-index: 25;
    width: min(420px, calc(100% - 32px)); display: flex; flex-direction: column;
    align-items: flex-start; gap: 8px; pointer-events: none; }
  .canvas-notices.rulers { left: 36px; width: min(420px, calc(100% - 52px)); }
  .canvas-notices > :global(*) { pointer-events: auto; }
</style>
