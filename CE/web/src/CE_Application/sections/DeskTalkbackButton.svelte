<script>
  import {onDestroy} from 'svelte';
  import {hostState,hostAudioDevices,holdTalkback} from '../stores/instrumentHost.js';
  let {mixId, owner} = $props();
  let heldMix = '';
  const active = $derived(!!mixId && $hostState.product.daw.talkbackMix === mixId);
  const ready = $derived(!!mixId && $hostAudioDevices.talkbackInput >= 0);

  function press() {
    if (heldMix || !ready) return;
    heldMix = mixId;
    holdTalkback(mixId,owner,true);
  }
  function release() {
    if (!heldMix) return;
    heldMix = '';
    holdTalkback('',owner,false);
  }
  $effect(() => {
    // A pointer can still be down when the destination is removed or switched.
    const destination = ready ? mixId : '';
    if (heldMix && destination !== heldMix) release();
  });
  onDestroy(release);
</script>

<svelte:window onblur={release} />
<svelte:document onvisibilitychange={() => { if (document.hidden) release(); }} />
<button type="button" disabled={!ready} aria-label="Hold to talk" aria-pressed={active}
  title={ready ? 'Hold to speak into this monitor mix' : 'Choose a talkback input in Audio & MIDI and a monitor mix'}
  onpointerdown={e => { if (e.button === 0) { e.currentTarget.setPointerCapture(e.pointerId); press(); } }}
  onpointerup={release} onpointercancel={release} onlostpointercapture={release}
  onkeydown={e => { if (e.key === ' ' || e.key === 'Enter') { e.preventDefault(); if (!e.repeat) press(); } }}
  onkeyup={e => { if (e.key === ' ' || e.key === 'Enter') { e.preventDefault(); release(); } }}
  onblur={release}>Talk</button>

<style>
  button {touch-action:none;}
  button[aria-pressed=true] {background:#8d342b;color:white;}
</style>
