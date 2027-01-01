<script>
  /**
   * The frame every modulator card shares: a power switch, the name you type over, a live
   * readout, Open / Save / Save as, restart and remove. What the modulator is (its picture and settings) is the body.
   */
  import HostConfirmButton from '../HostConfirmButton.svelte';
  import SavedPiece from '../SavedPiece.svelte';

  let {
    name = '', enabled = true, kind = 'modulator', readout = '', identity = '', testid = undefined, savedKind, id,
    onenable = () => {}, onrename = () => {}, onrestart = null, restartLabel = 'Restart', onremove = () => {},
    children,
  } = $props();
</script>

<article class="mod-card" class:disabled={!enabled} data-testid={testid}>
  <header>
    <button type="button" class="ctl power" class:on={enabled} aria-pressed={enabled}
            title={enabled ? `Switch this ${kind} off` : `Switch this ${kind} on`}
            onclick={() => onenable(!enabled)}>{enabled ? '●' : '○'}</button>
    <input class="name" value={name} aria-label={`${kind} name`}
           onchange={(e) => onrename(e.currentTarget.value)} />
    <SavedPiece kind={savedKind} label={kind} {id} suggested={name} showName={false} />
    {#if readout}<span class="readout">{readout}</span>{/if}
    <span class="spacer"></span>
    {#if onrestart}<button type="button" class="ghost" onclick={onrestart}>{restartLabel}</button>{/if}
    <HostConfirmButton identity={identity} aria-label={`Remove ${kind}`} title={`Remove ${kind}`}
                       onclick={onremove}>×</HostConfirmButton>
  </header>
  {@render children?.()}
</article>

<style>
  .mod-card { min-width: 0; display: flex; flex-direction: column; gap: 10px; padding: 10px;
              border: 1px solid var(--skin-grid, #393d40); border-left: 3px solid var(--mod-accent, var(--skin-bar, #d7863b)); background: var(--skin-card, #181c20); }
  .mod-card.disabled { border-left-color: var(--skin-gridS, #59616a); opacity: 0.67; }
  header { display: flex; align-items: center; gap: 8px; }
  .power { min-width: 28px; min-height: 26px; padding: 2px 6px; border-radius: 3px; cursor: pointer;
           color: var(--skin-dim, #737e87); background: transparent; border: 1px solid var(--skin-gridS, #3b434a); }
  .power.on { color: var(--skin-primary, #efad70); border-color: var(--skin-primary, #8f5a35); }
  .name { width: 160px; min-width: 0; border: 0; border-bottom: 1px solid var(--skin-gridS, #4a4f53); background: transparent;
          color: var(--skin-text, #e0e4e7); font: 650 13px var(--host-font, sans-serif); padding: 3px 2px; }
  .name:focus { outline: none; border-bottom-color: var(--mod-accent, var(--skin-bar, #d7863b)); }
  .readout { color: var(--skin-primary, #e2a46c); font: 11px var(--host-font-mono, monospace); white-space: nowrap; }
  .spacer { flex: 1; }
</style>
