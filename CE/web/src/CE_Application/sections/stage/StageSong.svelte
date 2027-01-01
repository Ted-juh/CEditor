<script>
  /**
   * The song on stage: its sections as large buttons (a tap goes there when this one ends, a second
   * tap at the next bar), the chord now and the one after it, and who plays each track.
   */
  import { hostSongChords, goToSection, setTrackByHand, stayInSection } from '../../stores/instrumentHost.js';
  import { arrangementBlocks } from '../../utils/stageScreen.js';
  import { blockAt } from '../../utils/songGrid.js';
  import { chordName } from '../../utils/chordNames.js';

  let { performance, song = null, showTracks = true } = $props();
  const arrangement = $derived(performance.arrangement);
  const playing = $derived(arrangement.playing);
  const blocks = $derived(arrangementBlocks(arrangement));
  const section = $derived(playing ? arrangement.items[arrangement.currentIndex] ?? null : null);
  const chord = $derived(playing && $hostSongChords.chord.length ? chordName($hostSongChords.chord) : '');
  const next = $derived(chord && $hostSongChords.nextChord.length ? chordName($hostSongChords.nextChord) : '');
  const tracks = $derived(showTracks ? song?.tracks ?? [] : []);
  const plays = (track) => !section || !!blockAt(performance, section.sceneId, track.trackId);
  const who = (track) => (track.byHand ? 'You' : plays(track) ? 'Song' : 'Rests');
</script>

<div class="song" data-testid="stage-arrangement">
  <div class="sections" role="group" aria-label="Sections">
    {#each arrangement.items as item, index (item.itemId)}
      {@const now = playing && arrangement.currentIndex === index}
      {@const queued = playing && arrangement.queuedIndex === index}
      <button type="button" class="ctl section" class:now class:queued class:done={playing && index < arrangement.currentIndex && !queued}
              style={`flex-grow:${item.bars}`} disabled={item.missing} data-testid="stage-section" aria-current={now ? 'true' : undefined}
              title={!playing ? 'Start the song here' : queued ? 'Tap again to go at the next bar' : 'Go here when this section ends'}
              onclick={() => goToSection(index)}>
        {#if now}<i style={`width:${arrangement.progress * 100}%`}></i>{/if}
        <b>{item.name || item.sceneName}</b><small>{now ? `${arrangement.bar} / ${item.bars}` : queued ? 'next' : item.bars}</small>
      </button>
    {/each}
  </div>
  {#if playing || tracks.length}
    <div class="under">
      {#if chord}<span class="chord" data-testid="stage-chord"><b>{chord}</b>{#if next}<em>then {next}</em>{/if}</span>{/if}
      {#if playing}
        <span class="left">{#if arrangement.staying}Staying in <b>{section?.name}</b>{:else}<b>{blocks.barsLeft}</b> {blocks.barsLeft === 1 ? 'bar' : 'bars'} to {blocks.nextName}{/if}</span>
        <button type="button" class="ctl stay" aria-pressed={arrangement.staying} data-testid="stage-stay"
                title="Repeat this section until you tap again" onclick={() => stayInSection(!arrangement.staying)}>Stay here</button>
      {/if}
      {#if tracks.length}
        <span class="tracks" role="group" aria-label="Who plays each track">
          {#each tracks as track (track.trackId)}
            <button type="button" class="ctl track" class:hand={track.byHand} class:rests={!track.byHand && !plays(track)} aria-pressed={track.byHand} data-testid="stage-track"
                    title={track.byHand ? 'You play this. Tap to give it back to the song' : 'The song plays this. Tap to play it yourself'}
                    onclick={() => setTrackByHand(track.trackId, !track.byHand)}><b>{track.name}</b><small>{who(track)}</small></button>
          {/each}
        </span>
      {/if}
    </div>
  {/if}
</div>

<style>
  .song { grid-column: 1 / -1; display: flex; flex-direction: column; gap: 10px; min-width: 0; margin-top: 4px; }
  .sections { display: flex; flex-wrap: wrap; gap: 5px; }
  button { font: 600 15px var(--stage-font); color: var(--stage-text); background: var(--stage-raised); border: 1px solid var(--stage-line); border-radius: 6px; cursor: pointer; }
  button small { font: 600 13px var(--stage-mono); color: var(--stage-soft); }
  .section { position: relative; flex: 1 1 84px; min-width: 84px; height: 52px; padding: 0 12px; overflow: hidden; display: flex; align-items: center; justify-content: space-between; gap: 8px; }
  .section b { position: relative; overflow: hidden; text-overflow: ellipsis; white-space: nowrap; }
  .section small { position: relative; white-space: nowrap; }
  .section i { position: absolute; inset: 0 auto 0 0; background: var(--stage-now-deep); }
  .section.now { border-color: var(--stage-now); box-shadow: inset 0 0 0 1px var(--stage-now); }
  .section.now b { font-size: 18px; }
  .section.queued { border-color: var(--stage-next); box-shadow: inset 0 0 0 1px var(--stage-next); background: var(--stage-next-surface); }
  .section.queued small { color: var(--stage-next); }
  .section.done:not(:hover) { opacity: .6; }
  .section:disabled { opacity: .4; cursor: default; }
  .under { display: flex; flex-wrap: wrap; align-items: center; gap: 10px 16px; }
  .chord { display: flex; align-items: baseline; gap: 12px; min-width: 190px; }
  .chord b { font-size: clamp(34px, 5cqw, 84px); line-height: 1; font-weight: 800; }
  .chord em { font: 600 clamp(18px, 2cqw, 32px) var(--stage-font); color: var(--stage-next); }
  .left { font: 16px var(--stage-font); color: var(--stage-soft); white-space: nowrap; }
  .left b { color: var(--stage-text); }
  .stay, .track { height: 44px; padding: 0 14px; white-space: nowrap; }
  .stay[aria-pressed='true'] { background: var(--stage-now); border-color: var(--stage-now); color: #1a1206; }
  .tracks { display: flex; flex-wrap: wrap; gap: 5px; margin-left: auto; }
  .track { display: flex; align-items: center; gap: 9px; border-left: 4px solid var(--stage-live); }
  .track small { color: var(--stage-live); }
  .track.rests { border-left-color: var(--stage-line-strong); }
  .track.rests small { color: var(--stage-dim); }
  .track.hand { border-color: var(--stage-now); border-left-color: var(--stage-now); background: var(--stage-now-surface); }
  .track.hand small { color: var(--stage-now); }
  :global(.stage.daylight) .stay[aria-pressed='true'] { color: #fff; }
</style>
