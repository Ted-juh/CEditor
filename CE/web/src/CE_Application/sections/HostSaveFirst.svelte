<script>
  /** HostSaveFirst.svelte — asked before another rack or show takes the place of one with unsaved
   *  changes. It keeps clear of the native plug-in pane, whose windows lie over the page's right side. */
  import { onMount } from 'svelte';
  import { hostSaveFirst } from '../stores/instrumentHost.js';
  let dialog;
  const ask = $hostSaveFirst;
  let name = $state('');
  onMount(() => dialog.showModal());
  function answer(extra) {
    dialog.close();
    if (extra) ask.go(extra);
  }
  function focused(node) { node.focus(); }
</script>

<dialog bind:this={dialog} aria-labelledby="save-first-title" onclose={() => hostSaveFirst.set(null)} data-testid="save-first">
  <form onsubmit={(e) => { e.preventDefault(); answer({ saveFirst: true, saveName: name.trim() }); }}>
    <h2 id="save-first-title">{ask.name ? `Save the changes to “${ask.name}” first?` : `Save this ${ask.kind} first?`}</h2>
    <p>{ask.kind === 'rack' ? 'Another rack takes its place. Your songs stay.' : 'Its songs, Launcher and recordings make way for the other show.'}</p>
    {#if !ask.name}
      <label>Name<input type="text" maxlength="80" bind:value={name} use:focused data-testid="save-first-name" /></label>
    {/if}
    <div class="actions">
      <button type="button" onclick={() => answer(null)}>Cancel</button>
      <button type="button" onclick={() => answer({})} data-testid="save-first-no">Don’t save</button>
      <button type="submit" class="primary" disabled={!ask.name && !name.trim()} data-testid="save-first-yes">Save</button>
    </div>
  </form>
</dialog>

<style>
  dialog { position: fixed; inset: 0 var(--native-dock-width, 0%) 0 0; margin: auto; box-sizing: border-box; width: min(27rem, calc(100% - var(--native-dock-width, 0%) - 24px));
    height: fit-content; padding: 1.1rem 1.25rem; background: var(--skin-card, #181f26); color: var(--skin-text, #eef2f5); border: 1px solid var(--skin-gridS, #465868); border-radius: 6px; font-size: 14px; }
  dialog::backdrop { background: #0008; }
  h2 { margin: 0 0 .6rem; font-size: 1.05rem; }
  p { margin: 0 0 .8rem; line-height: 1.45; }
  label { display: flex; flex-direction: column; gap: 6px; }
  input { box-sizing: border-box; width: 100%; height: 32px; font-size: 14px; }
  .actions { display: flex; justify-content: flex-end; gap: 8px; margin-top: 1rem; }
  button { height: 32px; padding: 0 14px; font-size: 14px; }
  :global(.host-workspace.host-workspace.host-workspace) dialog button.primary { background: var(--host-accent-surface, #25465a); }
</style>
