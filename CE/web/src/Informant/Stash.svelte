<script>
  import { onMount, tick } from 'svelte';
  import { call } from './bridge.js';
  import { parseHex, formatTime } from './midiDescribe.js';

  let { output } = $props();
  let names = $state([]);
  let selected = $state(null);
  let field = $state();
  let name = $state('');
  let removing = $state('');
  let busy = $state(false);
  let sending = $state('');
  let error = $state('');
  let message = $state('');

  export async function choose(row) {
    if (busy) return;
    selected = row;
    name = removing = message = error = '';
    await tick();
    field?.focus();
  }

  async function run(action) {
    if (busy) return;
    busy = true;
    error = message = '';
    try {
      await action();
    } catch (e) {
      error = e.message;
    } finally {
      busy = false;
    }
  }

  async function refresh() {
    names = (await call('stashList')).names;
  }
  onMount(() => { run(refresh); });

  async function save() {
    const key = name.trim();
    const source = selected.capture ? { capture: selected.capture } : { bytes: parseHex(selected.hex) };
    await call('stashSave', { name: key, ...source });
    selected = null;
    message = 'Saved ' + key + '.syx';
    await refresh();
  }

  async function send(key) {
    sending = key;
    try {
      await call('stashSend', { name: key });
    } catch (e) {
      sending = '';
      throw e;
    }
  }

  // The output panel reports driver failures. An unrelated port change
  // while the driver is working must not end the progress indication.
  export function updateSend(state) {
    if (state.pendingSends === 0) sending = '';
  }

  async function remove(key) {
    await call('stashDelete', { name: key });
    removing = '';
    message = 'Deleted ' + key;
    await refresh();
  }
</script>

<section aria-label="Stash">
  <h2>Stash</h2>
  {#if selected}
    <form onsubmit={e => { e.preventDefault(); run(save); }}>
      <p>{selected.portName} · {formatTime(selected.t)} · {selected.length} bytes</p>
      <input bind:this={field} bind:value={name} disabled={busy} maxlength="64"
             aria-label="Patch name" placeholder="Patch name" />
      <button disabled={busy || !name.trim()}>Save .syx</button>
      <button type="button" disabled={busy} onclick={() => { selected = null; error = ''; }}>Cancel</button>
    </form>
  {/if}
  {#if names.length}
    <p>{output ? 'Send to ' + (output.label || output.displayName) : 'Choose an open output to send.'}</p>
    {#each names as key (key)}
      <div>
        <strong>{key}</strong>
        {#if removing === key}
          <button disabled={busy} onclick={() => run(() => remove(key))}>Confirm delete</button>
          <button disabled={busy} onclick={() => removing = ''}>Cancel</button>
        {:else}
          <button disabled={busy || !!sending || !output} onclick={() => run(() => send(key))}>Send</button>
          <button disabled={busy} onclick={() => removing = key}>Delete</button>
        {/if}
      </div>
    {/each}
  {:else if !selected && !busy && !error}
    <p>Use Stash on a SysEx message to save a patch.</p>
  {/if}
  {#if error}<p role="alert">{error}</p>{/if}
  <p role="status">{sending ? `Sending ${sending}…` : message}</p>
</section>

<style>
  section { margin-top: 18px; padding-top: 12px; border-top: 1px solid #3a3e47; overflow-wrap: anywhere; }
  h2 { margin: 0; font-size: 12px; color: #9ca3af; text-transform: uppercase; letter-spacing: .06em; }
  p { color: #aeb4be; font-size: 12px; margin: 7px 0; }
  strong { display: block; margin: 10px 0 3px; font-weight: 500; }
  input, button { background: #2a2d34; color: inherit; border: 1px solid #474b55;
    border-radius: 4px; padding: 4px 6px; font: inherit; font-size: 12px; }
  input { width: 100%; box-sizing: border-box; margin-bottom: 6px; }
  button { cursor: pointer; }
  button:hover:enabled { border-color: #c4b5fd; }
  button:disabled { opacity: .5; cursor: default; }
  [role=alert] { color: #fca5a5; }
  [role=status] { color: #6ee7b7; }
</style>
