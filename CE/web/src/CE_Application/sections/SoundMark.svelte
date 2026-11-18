<script>
  import { onDestroy } from 'svelte';
  import { hostState, holdPartSound, markPartSound } from '../stores/instrumentHost.js';
  let { partId } = $props();
  let pressed = $state('');
  let loading = $state(false);
  const unsubscribe = hostState.subscribe(() => { loading = false; });
  function press() {
    if (pressed || !$hostState.hasSoundMark) return;
    pressed = partId;
    loading = true;
    holdPartSound(pressed, true);
  }
  function release() {
    if (!pressed) return;
    const id = pressed;
    pressed = '';
    loading = false;
    holdPartSound(id, false);
  }
  function keyboard(event) {
    if (event.code !== 'Backquote' || event.ctrlKey || event.altKey || event.metaKey ||
        event.target?.closest?.('input,textarea,select,[contenteditable="true"],[role="dialog"]')) return;
    if (event.repeat || !$hostState.hasSoundMark) return;
    event.preventDefault();
    press();
  }
  onDestroy(() => { unsubscribe(); release(); });
</script>
<svelte:window onkeydown={keyboard} onkeyup={event => { if (event.code === 'Backquote') release(); }}
  onblur={release} />
<svelte:document onvisibilitychange={() => { if (document.hidden) release(); }} />
<button type="button" class="ghost" title="Remember this part’s current plug-in sound"
  disabled={!!pressed} onclick={() => markPartSound(partId)}>Mark</button>
<button type="button" class="ghost" disabled={!$hostState.hasSoundMark}
  aria-pressed={$hostState.heldSoundPart === partId} title="Hold here or hold the backtick key"
  onpointerdown={e => { if (e.button === 0) { e.currentTarget.setPointerCapture(e.pointerId); press(); } }}
  onpointerup={release} onpointercancel={release} onlostpointercapture={release}
  onkeydown={e => { if (e.key === ' ' || e.key === 'Enter') { e.preventDefault(); press(); } }}
  onkeyup={e => { if (e.key === ' ' || e.key === 'Enter') release(); }}
  onblur={release}>{loading ? 'Loading…' : $hostState.hasSoundMark ? 'Hold to compare' : 'Mark first'}</button>
