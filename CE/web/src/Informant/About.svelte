<script>
  // The licences come from the vendored libraries themselves, read when the page is built
  // (vite.informant.config.js, the virtual:informant-licences module), so they cannot drift.
  import nativeLicences from 'virtual:informant-licences';

  import { webNoticeText } from '../CE_Application/utils/legalNotices.js';
  const text = webNoticeText();
  const licences = text ? [...nativeLicences, { name: 'Web', what: 'Web software licences', url: '', text }] : nativeLicences;

  let { version = '', onclose } = $props();
  let open = $state(licences[0]?.name ?? '');
</script>

<div class="backdrop" role="presentation" onclick={onclose}>
  <div class="dialog" role="dialog" aria-modal="true" aria-label="About INFOrmant" tabindex="-1"
       onclick={(e) => e.stopPropagation()} onkeydown={(e) => e.key === 'Escape' && onclose?.()}>
    <h2>INFOrmant {version}</h2>
    <p>A MIDI monitor, part of the Modus Operandi programs. Its own code is under the
      GNU Affero General Public Licence, version 3, as the rest of the repository it is built from.</p>
    <p>It is built with these libraries, whose licences follow:</p>
    <div class="tabs">
      {#each licences as l (l.name)}
        <button class:on={open === l.name} onclick={() => (open = l.name)}>{l.name}</button>
      {/each}
    </div>
    {#each licences as l (l.name)}
      {#if open === l.name}
        <p class="what">{l.what} {#if l.url}<a href={l.url} target="_blank" rel="noreferrer">{l.url}</a>{/if}</p>
        <pre>{l.text}</pre>
      {/if}
    {/each}
    <button class="close" onclick={onclose}>Close</button>
  </div>
</div>

<style>
  .backdrop { position: fixed; inset: 0; background: rgba(0, 0, 0, 0.55); display: grid; place-items: center; }
  .dialog { width: min(720px, 92vw); max-height: 86vh; display: flex; flex-direction: column;
    background: #202227; border: 1px solid #3a3e47; border-radius: 6px; padding: 16px 18px; }
  h2 { margin: 0 0 8px; font-size: 16px; }
  p { margin: 0 0 8px; }
  .what { color: #c4c4cc; font-size: 12px; }
  a { color: #7cb2ff; }
  .tabs { display: flex; gap: 6px; margin: 4px 0 8px; flex-wrap: wrap; }
  button { background: #2a2d34; color: inherit; border: 1px solid #3a3e47; border-radius: 4px;
    padding: 4px 8px; font: inherit; cursor: pointer; }
  button.on { background: #36507a; border-color: #4d6fa6; }
  pre { flex: 1; overflow: auto; margin: 0; padding: 10px; background: #17181b; border-radius: 4px;
    font-size: 11px; white-space: pre-wrap; min-height: 160px; }
  .close { align-self: flex-end; margin-top: 10px; }
</style>
