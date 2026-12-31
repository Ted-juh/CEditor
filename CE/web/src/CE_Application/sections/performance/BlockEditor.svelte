<script>
  /** What stands under the song: the block that was clicked, big enough to write in. */
  import NoteEditor from './NoteEditor.svelte';
  import DrumGrid from './DrumGrid.svelte';
  import Segmented from '../../components/controls/Segmented.svelte';
  import { blockAt, patternBeats, patternOf, playingStep, trackBlocks, usesOf } from '../../utils/songGrid.js';
  import { laneNotes, setClipOptions, setSongBlock, setSteps } from '../../stores/instrumentHost.js';

  let { performance, song, track, section, onOpenPattern = () => {} } = $props();
  const clip = $derived(blockAt(performance, section.sceneId, track.trackId));
  const pattern = $derived(patternOf(performance, clip));
  const lane = $derived(pattern?.lanes.find((l) => l.type === 'note' || l.type === 'chord') ?? null);
  const beatsPerBar = $derived((performance.transport.timeSignatureNumerator * 4) / (performance.transport.timeSignatureDenominator || 4) || 4);
  const bars = $derived(patternBeats(pattern) / beatsPerBar);
  const uses = $derived(clip ? usesOf(performance, song, clip) : 0);
  const others = $derived(trackBlocks(performance, song, track.trackId));
  const block = (action, fields) => setSongBlock(song.itemId, track.trackId, section.sceneId, action, fields);
  let step = $state(-1);
</script>

<section class="block-editor" aria-label={`${track.name} in ${section.name}`} data-testid="song-block-editor">
  <div class="head">
    <h3>{track.name} in {section.name}</h3>
    {#if clip}
      <label>Block <input type="text" value={clip.name} onfocus={(e) => e.currentTarget.select()} onchange={(e) => setClipOptions(clip.clipId, { name: e.currentTarget.value })} /></label>
      <span class="field">Bars
        <Segmented options={[1, 2, 4, 8, 16].map((n) => ({ value: n, label: String(n), title: `${n} ${n === 1 ? 'bar' : 'bars'}, then it repeats` }))} value={bars} label="Bars" testid="song-block-bars"
                   onchange={(n) => block('length', { bars: n })} /></span>
      <span class="gap"></span>
      {#if uses > 1}
        <span class="uses">plays {uses} times</span>
        {#if others.length && song.sections.some((s) => s.sceneId !== section.sceneId && blockAt(performance, s.sceneId, track.trackId) === clip)}
          <button type="button" title={`A copy for ${section.name} only`} onclick={() => block('own')}>Make this one different</button>
        {/if}
      {/if}
      <button type="button" title="Swing, energy, more lanes and every setting of a step" onclick={() => onOpenPattern(pattern.patternId)}>All settings</button>
      <button type="button" onclick={() => block('remove')}>Remove</button>
    {/if}
  </div>
  {#if !clip}
    <div class="empty">
      <button type="button" class="primary" data-testid="song-block-new" onclick={() => block('new', { bars: track.kind === 'chords' ? Math.min(8, section.bars) : track.kind === 'drums' ? 1 : 2 })}>+ New block</button>
      {#if others.length}<span>or play one it has already:</span>{/if}
      {#each others as other (other.clipId)}
        <button type="button" onclick={() => block('put', { clipId: other.clipId })}>{other.name}</button>
      {/each}
      <span class="help">Leave it empty to play it yourself.</span>
    </div>
  {:else if track.kind === 'drums'}
    <DrumGrid {pattern} {clip} onedit={(drum, steps) => setSteps(pattern.patternId, drum.laneId, steps)}
              onhear={(drum) => laneNotes(pattern.patternId, drum.laneId, [drum.drumNote])} />
  {:else if lane}
    <NoteEditor {lane} playing={playingStep(clip, pattern, lane)} selected={step} onselect={(i) => (step = i)}
                onedit={(steps) => setSteps(pattern.patternId, lane.laneId, steps)} onhear={(notes) => laneNotes(pattern.patternId, lane.laneId, notes)} />
  {/if}
</section>

<style>
  .head, .empty { display: flex; align-items: center; gap: 12px; flex-wrap: wrap; font-size: 13px; }
  .head { margin-bottom: 8px; }
  h3 { margin: 0; font-size: 16px; }
  label, .field { display: flex; align-items: center; gap: 6px; color: var(--skin-label, #98a4ae); }
  input { width: 170px; height: 32px; box-sizing: border-box; font-size: 13px; }
  button { height: 32px; padding: 0 12px; font-size: 13px; }
  .gap { flex: 1; }
  .uses, .help, .empty span { color: var(--skin-label, #98a4ae); }
  .help { margin-left: auto; }
</style>
