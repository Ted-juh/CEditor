<script>
  /**
   * HostProOffer.svelte — the popup the Free edition shows when somebody adds a second plug-in
   * (Michael, 2026-12-30): what Free does, what Pro does, and where the key goes.
   *
   * It opens only on that try, never by itself. The dialog keeps clear of the native plug-in
   * pane, whose windows lie over the page's right side.
   */
  import { onMount } from 'svelte';
  let { onclose, onenterkey } = $props();
  let dialog;
  onMount(() => dialog.showModal());
  function enterKey() {
    dialog.close();
    onenterkey();
  }
</script>

<dialog bind:this={dialog} aria-labelledby="host-pro-offer-title" {onclose} data-testid="host-pro-offer">
  <h2 id="host-pro-offer-title">Want more than one plug-in?</h2>
  <p>The Free edition loads one plug-in at a time. To swap it, drop the new one on the part that has it.</p>
  <p><strong>HoSTage Pro</strong> loads as many as you like, and adds:</p>
  <ul>
    <li>Patterns and clips</li>
    <li>Scenes and setlists</li>
    <li>Return buses and extra outputs</li>
    <li>Script actions</li>
  </ul>
  <p>You buy it once. There is no subscription.</p>
  <div class="actions">
    <button type="button" class="ghost" onclick={() => dialog.close()}>Not now</button>
    <button type="button" class="primary" onclick={enterKey} data-testid="host-pro-offer-key">Enter a licence key…</button>
  </div>
</dialog>

<style>
  dialog {
    position: fixed;
    inset: 0 var(--native-dock-width, 0%) 0 0;
    margin: auto;
    box-sizing: border-box;
    width: min(26rem, calc(100% - var(--native-dock-width, 0%) - 24px));
    height: fit-content;
    padding: 1.1rem 1.25rem;
    background: var(--skin-card, #181f26);
    color: var(--skin-text, #eef2f5);
    border: 1px solid var(--skin-gridS, #465868);
    border-radius: 6px;
  }
  dialog::backdrop { background: #0008; }
  h2 { margin: 0 0 .6rem; font-size: 1.05rem; }
  p { margin: .5rem 0; line-height: 1.45; }
  ul { margin: .3rem 0 .6rem; padding-left: 1.2rem; line-height: 1.5; }
  .actions { display: flex; justify-content: flex-end; gap: .5rem; margin-top: 1rem; }
  button { padding: .45rem .8rem; color: inherit; border: 1px solid var(--skin-gridS, #465868); border-radius: 4px; cursor: pointer; }
  .ghost { background: transparent; }
  .primary { background: var(--host-accent-surface, #25465a); }
</style>
