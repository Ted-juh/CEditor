<script>
  import { onDestroy } from 'svelte';
  import { call, sendTracked } from './bridge.js';
  import { identityReply, identityRequest } from './interrogate.js';

  let { output, ports, profiles, paused } = $props();
  let listening = $state(false);
  let replies = $state([]);
  let note = $state('');
  let error = $state('');
  let busy = $state(false);
  // Count actual replies, including identical ones that share a display line.
  let pending = new Map();
  let devices = $state.raw(new Map());
  let timer;
  let deadline = 0;
  let sentAt;
  let early = [];
  const inputs = $derived(ports.filter(p => p.open));
  const unavailable = $derived(!output?.open || !inputs.length || paused || listening || busy);
  onDestroy(() => clearTimeout(timer));

  export function receive(batch) {
    if (!listening || performance.now() > deadline) return;
    for (const message of batch.messages ?? []) {
      const input = inputs.find(p => p.id === message.port);
      if (!input) continue;
      const reply = identityReply(message);
      if (!reply) continue;
      // An unrelated identity reply can arrive while the request waits behind a dump.
      // Hold candidates until we know when the sender actually called the driver.
      if (sentAt == null) {
        if (early.length <= 256) early.push(message);
        continue;
      }
      if (message.t < sentAt) continue;
      pending.set(input.id, pending.has(input.id) ? null : reply.device);
      const label = input.label || input.displayName;
      const line = `${label} · ${reply.maker} · device ${reply.device}, family ${reply.family}, model ${reply.model}, version ${reply.version}`;
      if (!replies.includes(line)) replies.push(line);
    }
  }

  async function ask(patch) {
    if (unavailable) return;
    busy = true;
    replies = [];
    note = error = '';
    if (!patch) {
      // A fast synth can answer before the bridge promise resolves.
      pending = new Map();
      early = [];
      sentAt = null;
      listening = true;
      deadline = Infinity;
    }
    try {
      if (patch) {
        await call('send', { bytes: [...patch] });
        note = 'Patch requested. Look for SysEx in the monitor.';
        return;
      }
      sentAt = await sendTracked(identityRequest);
      if (!Number.isFinite(sentAt)) throw new Error('Missing send time.');
      if (early.length > 256) throw new Error('Too many identity replies. Try again with fewer inputs.');
      receive({ messages: early });
      deadline = performance.now() + 2000;
      timer = setTimeout(() => {
        devices = pending;
        listening = false;
        if (!replies.length) note = 'No identity reply in two seconds.';
      }, 2000);
    } catch (e) {
      clearTimeout(timer);
      listening = false;
      if (!patch) { devices = new Map(); replies = []; }
      error = e.message;
    } finally {
      early = [];
      busy = false;
    }
  }
</script>

<section aria-label="Interrogate">
  <h2>Interrogate</h2>
  <button disabled={unavailable} onclick={() => ask(null)}>Who is there?</button>
  {#if listening}
    <p>{busy ? 'Waiting for the output…' : 'Listening for two seconds…'}</p>
  {:else if paused}
    <p>Resume the monitor to ask for a reply.</p>
  {:else if !inputs.length || !output?.open}
    <p>Open an input and choose an output.</p>
  {/if}
  <div role="status">
    {#each replies as line}<p>{line}</p>{/each}
    {#if note}<p>{note}</p>{/if}
  </div>
  {#if error}<p role="alert">{error}</p>{/if}
  {#each inputs as port (port.id)}
    {@const profile = profiles[port.profile?.fileName]}
    {@const patch = profile?.patch?.(devices.get(port.id))}
    {#if patch}
      <p>{port.label || port.displayName} · {profile.summary.name}</p>
      {#if patch.deviceId != null}
        <p>device ID {patch.deviceId}, {patch.fromReply ? 'from its reply' : 'from the profile default'}</p>
      {/if}
      {#if output?.open}<p>Send to {output.label || output.displayName}</p>{/if}
      <button disabled={unavailable} onclick={() => ask(patch.bytes)}>Ask for the current patch</button>
    {/if}
  {/each}
</section>

<style>
  section { border-top: 1px solid #3a3e47; margin-top: 16px; padding-top: 12px; overflow-wrap: anywhere; }
  h2 { font-size: 12px; text-transform: uppercase; letter-spacing: .06em; color: #9ca3af; margin: 0 0 8px; }
  p { font-size: 12px; line-height: 1.45; color: #c4c4cc; margin: 6px 0; }
  [role=alert] { color: #fca5a5; }
  button { background: #2a2d34; color: inherit; border: 1px solid #474b55; border-radius: 4px;
    padding: 4px 7px; font: inherit; font-size: 12px; cursor: pointer; }
  button:hover:enabled { border-color: #93c5fd; }
  button:disabled { opacity: .5; cursor: default; }
</style>
