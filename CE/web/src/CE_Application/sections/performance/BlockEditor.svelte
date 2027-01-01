<script>
  /** What stands under the song: the block that was clicked, big enough to write in. */
  import Trash from 'lucide-svelte/icons/trash-2';
  import NoteEditor from './NoteEditor.svelte';
  import DrumGrid from './DrumGrid.svelte';
  import ChordEditor from './ChordEditor.svelte';
  import TrackChords from './TrackChords.svelte';
  import SavedPiece from '../SavedPiece.svelte';
  import Segmented from '../../components/controls/Segmented.svelte';
  import { blockAt, patternBeats, followedNote, patternOf, playingAt, sectionChords, trackBlocks, usesOf } from '../../utils/songGrid.js';
  import { hostPlayhead } from '../../utils/playhead.js';
  import { chordName } from '../../utils/chordNames.js';
  import { laneNotes, setClipOptions, setLaneSteps, setSongBlock, setSteps } from '../../stores/instrumentHost.js';

  let { performance, song, track, section, onOpenPattern = () => {} } = $props();
  const clip = $derived(blockAt(performance, section.sceneId, track.trackId));
  const pattern = $derived(patternOf(performance, clip));
  const lane = $derived(pattern?.lanes.find((l) => l.type === 'note' || l.type === 'chord') ?? null);
  const beatsPerBar = $derived((performance.transport.numerator * 4) / (performance.transport.denominator || 4) || 4);
  const bars = $derived(patternBeats(pattern) / beatsPerBar);
  const uses = $derived(clip ? usesOf(performance, song, clip) : 0);
  const others = $derived(trackBlocks(performance, song, track.trackId));
  const block = (action, fields) => setSongBlock(song.itemId, track.trackId, section.sceneId, action, fields);
  let step = $state(-1);
  const savedLabel = $derived({ notes: 'Notes', drums: 'Drum grid', chords: 'Chords' }[track.kind]);
  const chords = $derived(sectionChords(performance, song, section.sceneId));
  const follows = $derived(track.kind === 'notes' && track.follow !== 'off');
  // What you press sounds as it will over the section's first chord.
  const hear = (notes) => laneNotes(pattern.patternId, lane.laneId, follows ? notes.map((n) => followedNote(n, track.follow, chords[0])) : notes);
</script>

<section class="block-editor" aria-label={`${track.name} in ${section.name}`} data-testid="song-block-editor">
  <div class="head">
    <h3>{track.name} in {section.name}</h3>
    {#if clip}
      <label>Block <input type="text" value={clip.name} onfocus={(e) => e.currentTarget.select()} onchange={(e) => setClipOptions(clip.clipId, { name: e.currentTarget.value })} /></label>
      <SavedPiece kind={track.kind} label={savedLabel} id={pattern?.patternId} suggested={clip.name} showName={false} place={{ trackId: track.trackId, sceneId: section.sceneId }} />
      <span class="field">Bars
        <Segmented options={[1, 2, 4, 8, 16].map((n) => ({ value: n, label: String(n), title: `${n} ${n === 1 ? 'bar' : 'bars'}, then it repeats` }))} value={bars} label="Bars" testid="song-block-bars"
                   onchange={(n) => block('length', { bars: n })} /></span>
      <TrackChords {song} {track} />
      <span class="gap"></span>
      {#if uses > 1}
        <span class="uses">plays {uses} times</span>
        {#if others.length && song.sections.some((s) => s.sceneId !== section.sceneId && blockAt(performance, s.sceneId, track.trackId) === clip)}
          <button type="button" title={`A copy for ${section.name} only`} onclick={() => block('own')}>Make this one different</button>
        {/if}
      {/if}
      <button type="button" title="Swing, energy, more lanes and every setting of a step" onclick={() => onOpenPattern(pattern.patternId)}>All settings</button>
      <button type="button" class="icon" title="Remove this block" aria-label="Remove this block" onclick={() => block('remove')}><Trash size={16} /></button>
    {/if}
  </div>
  {#if !clip}
    <div class="empty">
      <button type="button" class="primary" data-testid="song-block-new" onclick={() => block('new', { bars: track.kind === 'chords' ? Math.min(4, section.bars) : track.kind === 'drums' ? 1 : 2 })}>+ New block</button>
      <SavedPiece kind={track.kind} label={savedLabel} showName={false} nosave="There is no block to save yet" place={{ trackId: track.trackId, sceneId: section.sceneId }} />
      {#if others.length}<span>or play one it has already:</span>{/if}
      {#each others as other (other.clipId)}
        <button type="button" onclick={() => block('put', { clipId: other.clipId })}>{other.name}</button>
      {/each}
      <span class="help">Leave it empty to play it yourself.</span>
    </div>
  {:else if track.kind === 'drums'}
    <DrumGrid {pattern} {clip} onedit={(lanes) => setLaneSteps(pattern.patternId, lanes)}
              onhear={(drum) => laneNotes(pattern.patternId, drum.laneId, [drum.drumNote])} />
  {:else if track.kind === 'chords' && lane?.type === 'chord'}
    <ChordEditor {lane} {beatsPerBar} at={playingAt(clip, lane, $hostPlayhead)}
                 onedit={(steps) => setSteps(pattern.patternId, lane.laneId, steps)} onhear={hear} />
  {:else if lane}
    {#if follows}
      <p class="follow" data-testid="song-follow-note">{track.follow === 'root' ? 'Write as if the chord were C: C plays its root, E its third, G its fifth.' : 'Every note goes to the closest note of the chord.'}
        {#if chords.length}Chords in {section.name}: <b>{chords.map(chordName).filter((c, i, all) => c !== all[i - 1]).join(' · ')}</b>{:else}{section.name} has no chords yet, so it plays as written.{/if}</p>
    {/if}
    <NoteEditor {lane} at={playingAt(clip, lane, $hostPlayhead)} selected={step} onselect={(i) => (step = i)} degrees={follows && track.follow === 'root'}
                onedit={(steps) => setSteps(pattern.patternId, lane.laneId, steps)} onhear={hear} />
  {/if}
</section>

<style>
  .head, .empty { display: flex; align-items: center; gap: 12px; flex-wrap: wrap; font-size: 13px; }
  .head { margin-bottom: 8px; }
  h3 { margin: 0; font-size: 16px; }
  label, .field { display: flex; align-items: center; gap: 6px; color: var(--skin-label, #98a4ae); }
  input { width: 170px; height: 32px; box-sizing: border-box; font-size: 13px; }
  button { height: 32px; padding: 0 12px; font-size: 13px; }
  .icon { display: inline-grid; place-items: center; width: 32px; padding: 0; }
  .gap { flex: 1; }
  .follow { margin: 0 0 6px; font-size: 13px; color: var(--skin-label, #98a4ae); } .follow b { margin-left: 4px; color: #ecd48c; }
  .uses, .help, .empty span { color: var(--skin-label, #98a4ae); }
  .help { margin-left: auto; }
</style>
