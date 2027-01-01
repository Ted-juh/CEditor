<script>
  /**
   * Play, stop and the way through the song: the same buttons in the header and over the song.
   * With a song page open they work on that song, otherwise on the one that is up. Without a song
   * they play the patterns, and there are no bars to step through.
   */
  import { hostState, moveSong, setArrangementOptions, transportPlay, transportStop } from '../stores/instrumentHost.js';
  import { songOnPage, songPlace } from '../utils/songTransport.js';

  let { compact = false } = $props();

  const performance = $derived($hostState.performance);
  const place = $derived(songPlace(performance, $songOnPage));
  const playing = $derived($songOnPage ? place.playing : performance.transport.playing);

  // Held down, back and forward keep going.
  let held = 0;
  function press(event, by) {
    if (event.button !== 0) return;
    step(by);
    held = setTimeout(function again() { step(by); held = setTimeout(again, 130); }, 400);
  }
  const release = () => clearTimeout(held);
  const step = (by) => moveSong($songOnPage, { by });
  const byKey = (event, by) => { if (event.detail === 0) step(by); };
  $effect(() => release);
</script>

<svelte:window onpointerup={release} onblur={release} />

<span class="buttons" class:compact role="group" aria-label={compact ? 'Transport' : 'Song transport'} data-testid={compact ? 'host-transport-buttons' : 'song-transport'}>
  <button type="button" title="To the beginning" aria-label="To the beginning" data-testid="transport-start" onclick={() => moveSong($songOnPage, { bars: 0 })}>
    <svg viewBox="0 0 20 16"><path d="M3 1h3v14H3zM18 1v14L7 8z" /></svg></button>
  <button type="button" title="A bar back (hold to keep going)" aria-label="A bar back" data-testid="transport-back" disabled={!place.bars}
          onpointerdown={(e) => press(e, -1)} onpointerleave={release} onclick={(e) => byKey(e, -1)}>
    <svg viewBox="0 0 20 16"><path d="M10 1v14L0 8zM20 1v14L10 8z" /></svg></button>
  <button type="button" class="play" class:on={playing} title="Play from the white line (space bar)" aria-label="Play" aria-pressed={playing} data-testid="transport-play"
          onclick={() => { if (!playing) transportPlay($songOnPage); }}>
    <svg viewBox="0 0 20 16"><path d="M4 0v16l14-8z" /></svg></button>
  <button type="button" title="Stop (space bar). Press it again to go to the beginning" aria-label="Stop" data-testid="transport-stop" onclick={() => transportStop()}>
    <svg viewBox="0 0 20 16"><path d="M4 2h12v12H4z" /></svg></button>
  <button type="button" title="A bar forward (hold to keep going)" aria-label="A bar forward" data-testid="transport-forward" disabled={!place.bars}
          onpointerdown={(e) => press(e, 1)} onpointerleave={release} onclick={(e) => byKey(e, 1)}>
    <svg viewBox="0 0 20 16"><path d="M0 1v14l10-7zM10 1v14l10-7z" /></svg></button>
  <button type="button" class="loop" class:on={place.loop} title="Loop: start the song again when it ends" aria-label="Loop the song" aria-pressed={place.loop} data-testid="transport-loop" disabled={!place.bars}
          onclick={() => setArrangementOptions({ loop: !place.loop }, place.songId)}>
    <svg viewBox="0 0 20 16" class="line"><path d="M3 7V4h13l-3-3M17 9v3H4l3 3" /></svg></button>
</span>

<style>
  .buttons { display: inline-flex; gap: 6px; }
  :global(.host-workspace.host-workspace.host-workspace) .buttons button { width: 46px; height: 38px; min-width: 0; padding: 0; display: inline-flex; align-items: center; justify-content: center; }
  :global(.host-workspace.host-workspace.host-workspace) .buttons .play { width: 64px; }
  svg { flex: none; width: 20px; height: 16px; fill: currentColor; pointer-events: none; }
  svg.line { fill: none; stroke: currentColor; stroke-width: 2; }
  .buttons.compact { gap: 3px; }
  :global(.host-workspace.host-workspace.host-workspace) .buttons.compact button { width: 30px; height: 30px; }
  .compact svg { width: 16px; height: 13px; }
  :global(.host-workspace.host-workspace.host-workspace) .buttons .play.on, :global(.host-workspace.host-workspace.host-workspace) .buttons .play.on:hover { background: #1f3d2e; border-color: var(--skin-on, #58d68d); color: #fff; }
  :global(.host-workspace.host-workspace.host-workspace) .buttons .loop.on, :global(.host-workspace.host-workspace.host-workspace) .buttons .loop.on:hover { background: #1d3a52; border-color: #79b9ee; color: #fff; }
  button:disabled { opacity: .35; }
</style>
