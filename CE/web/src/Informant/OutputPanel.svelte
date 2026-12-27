<script>
  // The output: where MIDI thru goes, and what Send uses (CE/informant/src/MidiOutputs.h).
  // One output at a time; the inputs that pass on to it are ticked "Thru" in the inputs list.
  import { call } from './bridge.js';
  import { chosenOutput, outputStatus, portKey, testNote } from './ports.js';

  // `programState`, not `state`: a variable called state would make $state below a store read.
  let { programState, onstate, onerror } = $props();

  const outputs = $derived(programState?.outputs ?? []);
  const chosen = $derived(chosenOutput(programState));
  const status = $derived(outputStatus(chosen));
  let sending = $state(false);

  async function pick(event) {
    const key = event.currentTarget.value;
    const output = outputs.find((o) => portKey(o) === key);
    onerror('');
    try {
      const answer = await call('setOutput', output
        ? { displayName: output.displayName, portName: output.portName, deviceName: output.deviceName ?? '',
            handle: output.handle ?? '' }
        : { none: true });
      onstate(answer);
      // An error about the chosen output shows under the picker; any other (the list was stale) at the top.
      if (answer?.error && !(answer.outputs ?? []).some((o) => o.error === answer.error)) onerror(answer.error);
      else if (answer?.warning) onerror(answer.warning);
    } catch (e) {
      onerror(e.message);
    }
  }

  async function sendTestNote() {
    sending = true;
    onerror('');
    try {
      await call('send', { bytes: testNote.on });
      await new Promise((done) => setTimeout(done, 300));
      await call('send', { bytes: testNote.off });
    } catch (e) {
      onerror(e.message);
    } finally {
      sending = false;
    }
  }
</script>

<section class="output" data-testid="output">
  <h2>Output</h2>
  <select aria-label="MIDI output" value={chosen ? portKey(chosen) : ''} onchange={pick}>
    <option value="">None</option>
    {#each outputs as output (portKey(output))}
      <option value={portKey(output)}>{output.label || output.displayName}{output.present ? '' : ' (not connected)'}</option>
    {/each}
  </select>
  <p class="status" class:ok={status.ok} class:error={status.error} role={status.error ? 'alert' : undefined}>{status.text}</p>
  {#if chosen?.open}
    <button class="link" disabled={sending} onclick={sendTestNote} title="Plays middle C on the output, to hear that it arrives">
      Send a test note
    </button>
  {/if}
  {#if programState?.thruFailed}
    <p class="status error">{programState.thruFailed} passed on but not taken by the output</p>
  {/if}
  {#if programState?.sendError}
    <p class="status error" role="alert">{programState.sendError}</p>
  {/if}
  {#if programState?.thruDropped}
    <p class="status error">{programState.thruDropped} not passed on: they came faster than the output took them</p>
  {/if}
</section>

<style>
  .output { margin-top: 16px; padding-top: 12px; border-top: 1px solid #2e3138; }
  h2 { font-size: 12px; text-transform: uppercase; letter-spacing: 0.06em; color: #9ca3af; margin: 0 0 8px; }
  select { width: 100%; background: #2a2d34; color: inherit; border: 1px solid #3a3e47; border-radius: 4px;
    padding: 4px 8px; font: inherit; }
  .status { margin: 4px 0 0; font-size: 12px; color: #9ca3af; }
  .status.ok { color: #6ee7a7; }
  .status.error { color: #fca5a5; }
  button.link { background: none; border: none; color: #7cb2ff; padding: 0; margin-top: 8px; font: inherit; cursor: pointer; }
  button.link:disabled { color: #8b8f98; cursor: default; }
</style>
