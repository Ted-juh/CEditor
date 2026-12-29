<script>
  // CONspire's licence, in About: Free or Pro, and a place to paste the code (CE/conspire/src/Licence.h).
  // What it changes: a Free export shows "Made with CONspire" each time it opens and is for
  // non-commercial use; a Pro export shows nothing and may be sold (Michael, 2026-12-29).
  import { onMount } from 'svelte';
  import { installLicence, isHostAvailable, onLicenceStatus, removeLicence, requestLicenceStatus } from '../bridge/bridge.js';

  let status = $state(null);
  let code = $state('');
  let busy = $state(false);

  onMount(() => {
    const off = onLicenceStatus((payload) => {
      status = payload ?? null;
      busy = false;
      if (payload && !payload.error && payload.edition === 'pro') code = '';
    });
    requestLicenceStatus();
    return off;
  });

  const pro = $derived(status?.edition === 'pro');

  function install() {
    if (!code.trim()) return;
    busy = true;
    installLicence(code.trim());
  }
</script>

{#if isHostAvailable() && status}
  <div class="licence" data-testid="conspire-licence">
    <h3 class="licence-title">Licence</h3>
    <div class="licence-edition">
      <span class={['badge', pro ? 'pro' : 'free']}>{pro ? 'Pro' : 'Free'}</span>
      {#if status.licensee}<span class="who">{status.licensee}{#if status.orderId} · order {status.orderId}{/if}</span>{/if}
    </div>
    <p class="licence-text">
      {#if pro}
        Exported plug-ins are yours to give away or sell, and open without any CONspire notice.
      {:else}
        Exported plug-ins show "Made with CONspire" each time they open, and are for non-commercial
        use. Pro removes the notice and lets you sell what you export.
      {/if}
    </p>
    {#if status.required}
      <!-- Why a code did not take, or that updates have lapsed. Not the shared library's words for
           "no licence", which are about HoSTage's plug-ins. -->
      {#if status.detail && !['unlicensed', 'licensed'].includes(status.state)}
        <p class="licence-detail">{status.detail}</p>
      {/if}
      {#if !pro}
        <textarea class="code" rows="3" placeholder="Paste your licence code" bind:value={code}
                  onfocus={(e) => e.currentTarget.select()}></textarea>
        <div class="row">
          <button class="btn" onclick={install} disabled={busy || !code.trim()}>Install</button>
        </div>
      {:else}
        <div class="row">
          <button class="btn" onclick={() => removeLicence()}>Remove from this computer</button>
        </div>
      {/if}
      {#if status.error}<p class="licence-error">{status.error}</p>{/if}
    {/if}
  </div>
{/if}

<style>
  .licence { margin-bottom: 18px; }
  .licence-title {
    font-size: 11px; color: #5B9BD5; text-transform: uppercase; letter-spacing: 0.5px;
    margin: 0 0 6px 0; padding-bottom: 4px; border-bottom: 1px solid #333;
  }
  .licence-edition { display: flex; align-items: center; gap: 8px; margin-bottom: 6px; }
  .badge { font-size: 11px; font-weight: 600; padding: 1px 8px; border-radius: 10px; }
  .badge.pro { background: #2F5D3A; color: #CFEAD6; }
  .badge.free { background: #3A3F46; color: #D0D5DB; }
  .who { color: #AAA; font-size: 12px; user-select: text; }
  .licence-text, .licence-detail { color: #AAA; font-size: 12px; line-height: 1.5; margin: 0 0 8px 0; }
  .licence-error { color: #E58C8C; font-size: 12px; margin: 6px 0 0 0; }
  .code {
    width: 100%; box-sizing: border-box; background: #1E1E1E; color: #DDD; border: 1px solid #4C555E;
    border-radius: 4px; font: 11px/1.4 ui-monospace, monospace; padding: 6px; resize: vertical;
  }
  .row { display: flex; gap: 8px; margin-top: 6px; }
  .btn {
    background: #383F47; border: 1px solid #4C555E; border-radius: 4px;
    color: #DDD; font-family: inherit; font-size: 11px; padding: 3px 10px; cursor: pointer;
  }
  .btn:hover:not(:disabled) { background: #454E57; color: #FFF; }
  .btn:disabled { opacity: 0.5; cursor: default; }
</style>
