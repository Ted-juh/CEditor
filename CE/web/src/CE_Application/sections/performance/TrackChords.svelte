<script>
  /** What a track has to do with the song's chords: a chords track is heard or only leads, a notes
      track goes along with them or not. */
  import Segmented from '../../components/controls/Segmented.svelte';
  import { leadTrack } from '../../utils/songGrid.js';
  import { setSongTrack } from '../../stores/instrumentHost.js';

  let { song, track } = $props();
  const lead = $derived(leadTrack(song));
</script>

<span class="field">Played by
  <Segmented options={[{ value: false, label: 'The song' }, { value: true, label: 'You', title: 'The song leaves this track to you; what is written stays' }]}
             value={track.byHand} label="Played by" testid="song-track-hand" onchange={(byHand) => setSongTrack(song.itemId, track.trackId, { byHand })} /></span>

{#if track.kind === 'chords'}
  <span class="field">Sound
    <Segmented options={[{ value: false, label: 'On' }, { value: true, label: 'Off', title: 'Not heard; the tracks that follow it still do' }]}
               value={track.silent} label="Sound of the chords" testid="song-chords-sound" onchange={(silent) => setSongTrack(song.itemId, track.trackId, { silent })} /></span>
{:else if track.kind === 'notes' && lead}
  <span class="field">Follow the chords
    <Segmented options={[{ value: 'off', label: 'Off', title: 'Plays what is written' },
                         { value: 'nearest', label: 'Nearest', title: 'Every note goes to the closest note of the chord' },
                         { value: 'root', label: 'Root', title: 'Written as if the chord were C: C plays its root, E its third, G its fifth' }]}
               value={track.follow} label="Follow the chords" testid="song-track-follow" onchange={(follow) => setSongTrack(song.itemId, track.trackId, { follow })} /></span>
{/if}

<style>
  .field { display: flex; align-items: center; gap: 6px; font-size: 13px; color: var(--skin-label, #98a4ae); white-space: nowrap; }
</style>
