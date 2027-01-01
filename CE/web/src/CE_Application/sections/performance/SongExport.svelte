<script>
  /** How a song that is being written to a file is doing, and where the last one went. */
  import X from 'lucide-svelte/icons/x';
  import { closeSongExport } from '../../stores/instrumentHost.js';

  /** `at`: the bar it is in, and how many there are. */
  let { file, at = null } = $props();
  const name = $derived(file.file.split(/[\\/]/).pop());
  const running = $derived(file.phase !== 'saved');
</script>

{#if file.phase}
  <div class="song-export" class:running role="status" data-testid="song-export">
    {#if running}<i class="dot"></i>{/if}
    <div class="words">
      <b>{#if file.phase === 'saved'}Saved {name}{:else if file.phase === 'ringing'}Waiting until the last sound is gone…{:else}Recording {file.name}…{/if}</b>
      <span>
        {#if file.phase === 'saved'}{file.file}{#if file.dropouts} · The sound dropped out {file.dropouts === 1 ? 'once' : `${file.dropouts} times`}. Record it again with a larger buffer if you hear it.{/if}
        {:else if file.phase === 'ringing'}{name}
        {:else}It plays once from the top. What you play along is in it too. Stop throws it away.{#if at}{` Bar ${at.bar} of ${at.bars}.`}{/if}{/if}
      </span>
    </div>
    <button type="button" onclick={closeSongExport} data-testid="song-export-close" title={running ? 'Stop, and throw the recording away' : 'Close'}
            aria-label={running ? 'Cancel' : 'Close'}>{#if running}Cancel{:else}<X size={16} />{/if}</button>
  </div>
{/if}

<style>
  .song-export { display: flex; align-items: center; gap: 12px; margin: 0 0 10px; padding: 8px 12px; border: 1px solid var(--host-line, #3b4652); border-radius: 6px; background: var(--host-surface-2, #1b222a); }
  .song-export.running { border-color: #e5484d; }
  .dot { width: 12px; height: 12px; border-radius: 50%; background: #e5484d; flex: none; }
  .words { display: grid; gap: 2px; flex: 1; min-width: 0; font-size: 13px; color: var(--host-text, #e6ebf0); }
  .words span { font-size: 12px; color: var(--host-text-soft, #9aa5b1); overflow-wrap: anywhere; }
  button { min-width: 32px; height: 32px; padding: 0 10px; display: grid; place-items: center; font: inherit; font-size: 13px; cursor: pointer;
    border: 1px solid var(--host-line, #3b4652); border-radius: var(--host-radius-control, 3px); background: transparent; color: var(--host-text, #e6ebf0); }
</style>
