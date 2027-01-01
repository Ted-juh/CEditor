<script>
  /** The line that runs over what is playing. `at` is 0..1 across its parent, or null for none. */
  let { at = null, head = false } = $props();
</script>

{#if at != null}
  <span class="over" class:head data-testid={head ? 'playhead-mark' : 'playhead'} aria-hidden="true"><b style:transform={`translateX(${at * 100}%)`}></b></span>
{/if}

<style>
  .over { position: absolute; inset: 0; z-index: 3; overflow: hidden; pointer-events: none; }
  b { position: absolute; inset: 0; border-left: 3px solid #fff; box-shadow: -1px 0 0 #0d1115, inset 1px 0 0 #0d1115; }
  /* Room for the mark to stick out at the left. It is cut off at the right: what sticks out there
     widens the page, and a scroll bar comes up. */
  .over.head { left: -8px; }
  .head b { left: 8px; border: 0; box-shadow: none; }
  .head b::before { content: ''; position: absolute; left: -6px; bottom: 0; border: 8px solid transparent; border-bottom-width: 0; border-top: 10px solid #fff; }
</style>
