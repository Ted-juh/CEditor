<script>
  import CommandSequenceEditor from "./CommandSequenceEditor.svelte";
  /**
   * Songs: the set on the left, the chosen song on the right. A song is built from sections,
   * each a scene held for a number of bars, drawn to scale on a timeline you drag: a block to
   * reorder it, its right edge to change its length. Soundcheck, preload and the rig check are
   * things done to the whole set before the show, so they sit together at the bottom.
   */
  import {
    hostState, exportSong, makeSongRigFromSound, setSceneOptions, addSong as addNewSong, addSongTrack, setSongTrack, removeSongTrack, removeSetlistItem, moveSetlistItem, setSetlistItem, setSetlistOptions,
    setlistGo, checkSetlistSoundcheck, startSoundcheck, finishSoundcheck,
    copyOfSongSection, removeArrangementItem, setArrangementItem,
  } from '../../stores/instrumentHost.js';
  import { dropIndex, songSummary, totalBars } from '../../utils/songSections.js';
  import { parseSongLength } from '../../utils/stageScreen.js';
  import { TRACK_KINDS, freshName } from '../../utils/songGrid.js';
  import { hostPlayhead } from '../../utils/playhead.js';
  import { sectionAt, songOnPage, songPlace } from '../../utils/songTransport.js';
  import TransportButtons from '../TransportButtons.svelte';
  import SavedPiece from '../SavedPiece.svelte';
  import SongExport from './SongExport.svelte';
  import SongGrid from './SongGrid.svelte';
  import BlockEditor from './BlockEditor.svelte';
  import TrackChords from './TrackChords.svelte';
  import ScrubValue from '../../components/controls/ScrubValue.svelte';
  import Segmented from '../../components/controls/Segmented.svelte';
  import { hostPartLabel, hostPartTitle } from "../../utils/hostTargetContext.js";
  import AssignmentLibrary from "./AssignmentLibrary.svelte";
  import ShowMidiCues from './ShowMidiCues.svelte';
  import SongBackingFiles from './SongBackingFiles.svelte';
  import ShowOscCues from './ShowOscCues.svelte';
  import ControllerPagePick from './ControllerPagePick.svelte';
  import HostConfirmButton from '../HostConfirmButton.svelte';
  import SetlistSoundcheckRow from '../SetlistSoundcheckRow.svelte';

  let { performance, rackCaptures = [], preloadFor = () => null, onShowMixer = () => {}, onOpenPattern = () => {} } = $props();

  const songs = $derived(performance.setlist.items);
  const current = $derived(performance.setlist.currentIndex);
  let pickedSongId = $state('');
  let knownSongCount = 0;
  const song = $derived(songs.find((s) => s.itemId === pickedSongId) ?? songs[Math.max(0, current)] ?? songs[0] ?? null);
  const songIndex = $derived(song ? songs.indexOf(song) : -1);
  $effect(() => {
    // A song just added is the one about to be written.
    const count = songs.length;
    if (count > knownSongCount && knownSongCount > 0) pickedSongId = songs[count - 1].itemId;
    knownSongCount = count;
  });

  const sceneName = (sceneId) => performance.scenes.find((s) => s.sceneId === sceneId)?.name ?? '';
  // Its sections are what plays while this song is current; editing them mid-way is refused.
  const playingThis = $derived(performance.arrangement.playing && song != null && performance.arrangement.songId === song.itemId);
  const plannedTotal = $derived(songs.every((s) => s.plannedSeconds > 0) && songs.length > 0
    ? songs.reduce((sum, s) => sum + s.plannedSeconds, 0) : 0);
  const clock = (seconds) => `${Math.floor(seconds / 60)}:${String(seconds % 60).padStart(2, '0')}`;

  function addSong() {
    addNewSong(freshName(`Song ${songs.length + 1}`, songs.map((s) => s.name)));
  }

  // A song opened from its file comes at the end of the set, and is the one on the page.
  let openedAt = $state(-1);
  $effect(() => {
    if (openedAt < 0 || songs.length <= openedAt) return;
    pickedSongId = songs[songs.length - 1].itemId;
    openedAt = -1;
  });

  // The transport, here and in the header, works on the song that is open.
  const playable = $derived(song?.sections.length ? song.itemId : '');
  $effect(() => { songOnPage.set(playable); return () => songOnPage.set(''); });
  const beatLength = $derived(4 / (performance.transport.denominator || 4));
  const barLength = $derived((performance.transport.numerator || 4) * beatLength);
  const place = $derived.by(() => {
    if (!song?.sections.length) return null;
    const running = playingThis ? $hostPlayhead.section : null;
    const at = running && song.sections[running.index] ? running : sectionAt(song.sections, songPlace(performance, song.itemId).cursor);
    const section = song.sections[at.index];
    const beats = Math.min(section.bars * barLength - 0.001, running ? at.beats : at.into * barLength);
    const bar = Math.floor(beats / barLength);
    return { index: at.index, progress: beats / (section.bars * barLength), name: section.name, bars: section.bars,
      bar: bar + 1, beat: Math.floor((beats - bar * barLength) / beatLength) + 1 };
  });

  const exporting = $derived(['waiting', 'recording', 'ringing'].includes(performance.songExport.phase));

  let assignment = $state(null);
  let hover = $state('');
  let rigOffer = $state(null);
  const focusedInstrument = $derived($hostState.rack.parts.find(p=>p.partId===$hostState.rack.focusedPartId && !p.hardware && !p.liveInput));
  const acceptsSong = $derived(assignment && (assignment.kind!=='sound' || focusedInstrument));
  function pick(source) {
    assignment = source;
    hover = '';
  }
  function over(event,id) {
    if (!acceptsSong) return;
    event.preventDefault();
    event.stopPropagation();
    event.dataTransfer.dropEffect = 'copy';
    hover = id;
  }
  function drop(event,id,scene = false) {
    if (!assignment || (scene && assignment.kind !== 'page')) return;
    event.preventDefault();
    event.stopPropagation();
    if (scene) setSceneOptions(id,{pageId:assignment.id,discreteAssignment:true});
    else if (assignment.kind==='sound' && focusedInstrument) {
      rigOffer = {itemId:id,song:songs.find(s=>s.itemId===id)?.name,partId:focusedInstrument.partId,
        part:hostPartLabel(focusedInstrument,$hostState.rack.parts.indexOf(focusedInstrument)),recordId:assignment.id,sound:assignment.name};
    }
    else if (assignment.kind!=='sound') setSetlistItem(id,assignment.kind === 'rack' ? {rackRecordId:assignment.id,discreteAssignment:true} : {pageId:assignment.id,discreteAssignment:true});
    pick(null);
  }
  function songScenes(item) {
    const ids = new Set([item.sceneId,...item.sections.map(s => s.sceneId)]);
    return performance.scenes.filter(s => ids.has(s.sceneId));
  }

  // ---- the set: drag a song by its grip to reorder, or Alt+arrows on a focused row --------
  let listElement = $state(null);
  let songDrag = $state(null);   // { itemId, from, to }
  function beginSongDrag(event, item, index) {
    event.preventDefault();
    event.currentTarget.setPointerCapture?.(event.pointerId);
    songDrag = { itemId: item.itemId, from: index, to: index };
  }
  function moveSongDrag(event) {
    if (!songDrag || !listElement) return;
    const rows = [...listElement.querySelectorAll('[data-song-row]')];
    const mids = rows.filter((_, i) => i !== songDrag.from).map((row) => { const r = row.getBoundingClientRect(); return r.top + r.height / 2; });
    songDrag = { ...songDrag, to: dropIndex(mids, event.clientY, -1) };
  }
  function endSongDrag() {
    if (songDrag && songDrag.to !== songDrag.from) moveSetlistItem(songDrag.itemId, songDrag.to);
    songDrag = null;
  }
  function songKey(event, item, index) {
    if (!event.altKey || (event.key !== 'ArrowUp' && event.key !== 'ArrowDown')) return;
    event.preventDefault();
    moveSetlistItem(item.itemId, Math.max(0, Math.min(songs.length - 1, index + (event.key === 'ArrowUp' ? -1 : 1))));
  }

  // ---- what is open under the song: a block, a section, a track, or a track being added -----
  let picked = $state(null);
  const songId = $derived(song?.itemId ?? '');     // an id, so an edit of the song closes nothing
  $effect(() => { songId; picked = null; });
  const parts = $derived($hostState.rack.parts.filter((p) => !p.liveInput));
  const section = $derived(picked?.itemId ? song?.sections.find((s) => s.itemId === picked.itemId) ?? null : null);
  const track = $derived(picked?.trackId ? song?.tracks.find((t) => t.trackId === picked.trackId) ?? null : null);
  let adding = $state({ kind: 'notes', partId: '', name: '' });
  function openAddTrack() {
    adding = { kind: 'notes', partId: $hostState.rack.focusedPartId || parts[0]?.partId || '', name: '' };
    picked = { kind: 'add-track' };
  }
  function addTrack() {
    const name = adding.name.trim() || { notes: 'Notes', chords: 'Chords', drums: 'Drums' }[adding.kind];
    addSongTrack(song.itemId, { kind: adding.kind, partId: adding.partId, name: freshName(name, song.tracks.map((t) => t.name)) });
    picked = null;
  }
</script>

<div class="perf-body setlist-body songs-page" data-testid="perf-setlist">
  <AssignmentLibrary onpick={pick} />
  {#if rigOffer}
    <div class="song-head" role="group" aria-label="Make a rig for this song">
      <span>Make a rig for {rigOffer.song} with {rigOffer.sound} on {rigOffer.part}?</span>
      <button type="button" onclick={()=>{makeSongRigFromSound(rigOffer.itemId,rigOffer.partId,rigOffer.recordId);rigOffer=null;}}>Make rig</button>
      <button type="button" onclick={()=>rigOffer=null}>Cancel</button>
    </div>
  {/if}
  <div class="songs-grid">
    <!-- The set ---------------------------------------------------------------------------- -->
    <section class="set" aria-label="The set">
      <div class="set-head">
        <span class="label">The set · {songs.length} {songs.length === 1 ? 'song' : 'songs'}{plannedTotal ? ` · ${clock(plannedTotal)}` : ''}</span>
        <button type="button" class="primary" data-testid="setlist-add-song" title="Add a song to the end of the set" onclick={addSong}>+ Song</button>
      </div>
      <div class="set-saved"><span class="label">Saved songs</span>
        <SavedPiece kind="song" label="Song" id={song?.itemId} suggested={song?.name} showName={false} nosave={song ? '' : 'Pick a song first'}
          onopened={() => (openedAt = songs.length)} /></div>
      {#if songs.length === 0}
        <div class="empty-hint">No songs yet. <strong>+ Song</strong> starts one, with a track for every instrument in your rack.</div>
      {/if}
      <div class="song-list" bind:this={listElement} role="listbox" aria-label="Songs">
        {#each songs as item, index (item.itemId)}
          {@const preload = preloadFor(item)}
          <div class="song-row" class:picked={song?.itemId === item.itemId} class:now={current === index}
               class:accept={!!acceptsSong} class:over={hover === item.itemId}
               ondragover={e=>over(e,item.itemId)} ondrop={e=>drop(e,item.itemId)}
               ondragleave={e=>{if (!e.currentTarget.contains(e.relatedTarget) && hover===item.itemId) hover='';}}
               class:dragging={songDrag?.itemId === item.itemId}
               class:drop-above={songDrag && songDrag.to === index && songDrag.from > index}
               class:drop-below={songDrag && songDrag.to === index && songDrag.from < index}
               data-song-row data-testid="song-row" role="option" aria-selected={song?.itemId === item.itemId} tabindex="0"
               onclick={() => (pickedSongId = item.itemId)} onkeydown={(e) => songKey(e, item, index)}>
            <span class="n">{index + 1}</span>
            <span class="song-text">
              <b>{item.name}</b>
              <small>{hover===item.itemId ? (assignment?.kind === 'rack' ? 'Set rig to ' : assignment?.kind === 'sound' ? 'Make rig with ' : 'Set page to ') + assignment?.name : songSummary(item, item.sceneName)}</small>
            </span>
            {#if current === index}<span class="chip now" title="The song on stage now">now</span>{/if}
            {#if preload}<span class={`chip ${preload.state}`} title={preload.error}>{preload.state === 'ready' ? 'ready' : preload.state}</span>{/if}
            <span class="grip" title="Drag to move; or Alt+↑/↓" role="presentation"
                  onpointerdown={(e) => beginSongDrag(e, item, index)} onpointermove={moveSongDrag}
                  onpointerup={endSongDrag} onpointercancel={() => (songDrag = null)}>⋮⋮</span>
            {#if assignment?.kind === 'page'}
              <div class="scene-targets">
                {#each songScenes(item) as scene (scene.sceneId)}
                  {@const key = item.itemId + '/' + scene.sceneId}
                  <span class="accept" role="group" aria-label={scene.name} class:over={hover===key}
                    ondragover={e=>over(e,key)} ondrop={e=>drop(e,scene.sceneId,true)}>
                    {scene.name}{hover===key ? ' · Set page to '+assignment.name : ''}
                  </span>
                {/each}
              </div>
            {/if}
          </div>
        {/each}
      </div>
    </section>

    <!-- The song --------------------------------------------------------------------------- -->
    {#if song}
      <section class="song" aria-label="Song" data-testid="song-editor">
        <div class="song-head">
          <label class="field name-field">Song
            <input type="text" class="setlist-name" value={song.name} aria-label={`Song name ${songIndex + 1}`}
                   data-testid="setlist-song-name" onchange={(e) => setSetlistItem(song.itemId, { name: e.currentTarget.value })} />
          </label>
          <div class="field" title="Keep the current tempo, or set the song's">Tempo
            <ScrubValue value={song.tempo} min={0} max={300} step={1} fineStep={0.1} label={`Tempo for ${song.name}`}
                        testid="setlist-tempo" format={(v) => (v > 0 ? `${Math.round(v * 10) / 10}` : 'keep')}
                        onchange={(tempo) => setSetlistItem(song.itemId, { tempo })} />
          </div>
          <div class="field" title="Added to the set transpose when this song plays">Song transpose
            <ScrubValue value={song.transpose ?? 0} min={-24} max={24} step={1} fineStep={1}
              label="Song transpose in semitones" onchange={(transpose) => setSetlistItem(song.itemId,{transpose})} />
          </div>
          <div class="field" title="How long the song should take on stage. The stage's timers count toward it.">Length
            <ScrubValue value={song.plannedSeconds} min={0} max={3600} step={15} fineStep={1}
                        label={`Planned length for ${song.name}`} testid="setlist-length"
                        format={(s) => (s > 0 ? clock(s) : 'none')} parse={parseSongLength}
                        onchange={(plannedSeconds) => setSetlistItem(song.itemId, { plannedSeconds })} />
          </div>
          <div class="field">Controller page
            <ControllerPagePick pages={$hostState.rack.pages} keepTitle="Keep the controller page that is showing"
                                value={song.pageId} label={`${song.name} controller page`} testid="song-page"
                                onchange={(pageId) => setSetlistItem(song.itemId, { pageId })} />
          </div>
          <span class="spacer"></span>
          {#if !song.sections.length}
            <button type="button" class="primary" data-testid="song-go" title="Make this the current song"
                    disabled={songIndex === current} onclick={() => setlistGo(songIndex)}>Go to this song</button>
          {/if}
        </div>

        <div class="timeline">
          <div class="timeline-head">
            <span class="label">Sections{song.sections.length ? ` · ${totalBars(song.sections)} bars` : ''}</span>
            {#if song.sections.length}
              <span class="hint">{playingThis ? 'Playing: stop to change the sections' : 'Click to open · drag to move · Ctrl+drag a block to copy · Ctrl+click for more blocks · right-click for the menu'}</span>
            {/if}
            <span class="spacer"></span>
            {#if song.sections.length}
              <span class="label">Export</span>
              <button type="button" data-testid="song-export-wav" disabled={exporting} title="Plays the song once and saves what you hear as a WAV file"
                      onclick={() => exportSong(song.itemId, 'wav')}>WAV…</button>
              <button type="button" data-testid="song-export-midi" title="Every track's notes, the tempo and the section names, to open in another program"
                      onclick={() => exportSong(song.itemId, 'midi')}>MIDI…</button>
              <button type="button" title="Only the tempo and the section names, as a MIDI file"
                      onclick={() => exportSong(song.itemId, 'markers')}>Markers…</button>
            {/if}
          </div>
          <SongExport file={performance.songExport} at={exporting && performance.songExport.songId === song.itemId && place ? { bar: totalBars(song.sections.slice(0, place.index)) + place.bar, bars: totalBars(song.sections) } : null} />
          {#if place}
            <div class="song-transport">
              <TransportButtons />
              <b data-testid="song-position">{place.name} {place.bar}.{place.beat}</b>
              <span class="hint">bar {place.bar} of {place.bars}</span>
            </div>
          {/if}
          <SongGrid {performance} {song} {parts} {place} playing={playingThis} {picked} onpick={(what) => (picked = what)} onaddtrack={openAddTrack} />
          {#if song.sections.length === 0 && performance.scenes.some((s) => !s.songId)}
            <div class="no-sections">
              <span>Or let the whole song stay on one scene:</span>
              <select class="setlist-scene" value={song.sceneId} data-testid="setlist-scene" aria-label={`${song.name} scene`}
                      onchange={(e) => setSetlistItem(song.itemId, { sceneId: e.currentTarget.value })}>
                <option value="">no scene (keep the sound)</option>
                {#if song.missing}<option value={song.sceneId}>scene is gone</option>{/if}
                {#each performance.scenes.filter((s) => !s.songId) as scene (scene.sceneId)}<option value={scene.sceneId}>{scene.name}</option>{/each}
              </select>
            </div>
          {/if}
          {#if picked?.kind === 'block' && track && section}
            {#key `${track.trackId}/${section.sceneId}`}<div class="under"><BlockEditor {performance} {song} {track} {section} {onOpenPattern} /></div>{/key}
          {:else if picked?.kind === 'add-track' || (picked?.kind === 'track' && track)}
            {@const isNew = picked.kind === 'add-track'}
            <div class="under section-editor" data-testid="song-track-editor">
              <label class="field">Name
                <input type="text" value={isNew ? adding.name : track.name} placeholder="Bass, Lead, Drums…" onfocus={(e) => e.currentTarget.select()}
                       oninput={(e) => { if (isNew) adding.name = e.currentTarget.value; }}
                       onchange={(e) => { if (!isNew) setSongTrack(song.itemId, track.trackId, { name: e.currentTarget.value }); }} />
              </label>
              <label class="field">Instrument
                <select value={isNew ? adding.partId : track.partId} onchange={(e) => (isNew ? (adding.partId = e.currentTarget.value) : setSongTrack(song.itemId, track.trackId, { partId: e.currentTarget.value }))}>
                  {#if !parts.some((p) => p.partId === (isNew ? adding.partId : track.partId))}<option value={isNew ? adding.partId : track.partId}>Choose…</option>{/if}
                  {#each parts as part (part.partId)}<option value={part.partId}>{hostPartTitle(part)}</option>{/each}
                </select>
              </label>
              {#if isNew}
                <div class="field">Plays
                  <Segmented options={TRACK_KINDS} value={adding.kind} label="What the track plays" testid="song-track-kind" onchange={(kind) => (adding.kind = kind)} />
                </div>
              {:else}<TrackChords {song} {track} />{/if}
              <span class="spacer"></span>
              {#if isNew}
                <button type="button" class="primary" data-testid="song-track-add" onclick={addTrack}>Add track</button>
                <button type="button" onclick={() => (picked = null)}>Cancel</button>
              {:else}
                <HostConfirmButton identity={track.trackId} title="Remove this track and what is written on it" aria-label="Remove track" type="button" class="ghost danger"
                                   onclick={() => { removeSongTrack(song.itemId, track.trackId); picked = null; }}>Remove track</HostConfirmButton>
              {/if}
            </div>
          {/if}
          {#if picked?.kind === 'section' && section && !playingThis}
            <div class="under section-editor" data-testid="song-section-editor">
              <label class="field">Section
                <input type="text" value={section.name} aria-label="Section name"
                       onchange={(e) => setArrangementItem(section.itemId, { name: e.currentTarget.value }, song.itemId)} />
              </label>
              {#if !performance.scenes.find((scene) => scene.sceneId === section.sceneId)?.songId}
              <label class="field">Scene
                <select value={section.sceneId} aria-label="Section scene"
                        onchange={(e) => setArrangementItem(section.itemId, { sceneId: e.currentTarget.value }, song.itemId)}>
                  {#if section.missing}<option value={section.sceneId}>scene is gone</option>{/if}
                  {#each performance.scenes as scene (scene.sceneId)}<option value={scene.sceneId}>{scene.name}</option>{/each}
                </select>
              </label>
              {/if}
              <div class="field">Bars
                <ScrubValue value={section.bars} min={1} max={128} step={1} label={`${section.name} bars`} testid="song-section-bars"
                            onchange={(bars) => setArrangementItem(section.itemId, { bars }, song.itemId)} />
              </div>
              <span class="spacer"></span>
              <button type="button" data-testid="song-section-copy" title="The same section again with blocks of its own, to change into a second one"
                      onclick={() => copyOfSongSection(song.itemId, freshName(section.name, song.sections.map((s) => s.name)), song.sections.indexOf(section) + 1, section.itemId)}>Duplicate section</button>
              <button type="button" class="ghost danger" data-testid="song-section-remove"
                      onclick={() => { removeArrangementItem(section.itemId, song.itemId); picked = null; }}>Remove section</button>
              {#key section.itemId}<CommandSequenceEditor owner={{ownerKind:"section",ownerId:section.itemId,songId:song.itemId}} steps={section.commandSteps}/>{/key}
              <label class="field notes-field section-chart">Lyrics and chords
                <textarea rows="3" value={section.chart} spellcheck="false"
                  onchange={(e) => setArrangementItem(section.itemId, { chart: e.currentTarget.value }, song.itemId)}></textarea>
              </label>
              <label><input type="checkbox" checked={section.useEnergy} onchange={e=>setArrangementItem(section.itemId,{useEnergy:e.currentTarget.checked},song.itemId)}/> Pattern energy</label>
              {#if section.useEnergy}
                {#each [['startEnergy','From',-100,100],['endEnergy','To',-100,100],['riseBars','Rise (bars)',0,8]] as field}
                <label>{field[1]} <input type="number" min={field[2]} max={field[3]} value={section[field[0]]} onchange={e=>setArrangementItem(section.itemId,{[field[0]]:Number(e.currentTarget.value)},song.itemId)}/></label>
                {/each}
              {/if}
            </div>
          {/if}
        </div>

        {#key song.itemId}
          <SongBackingFiles {song} />
          {#key song.itemId}<CommandSequenceEditor owner={{ownerKind:"song",ownerId:song.itemId}} steps={song.commandSteps}/>{/key}
              <ShowMidiCues cues={song.midiCues} onsave={midiCues => setSetlistItem(song.itemId,{midiCues})} />
          <ShowOscCues cues={song.oscCues} onsave={oscCues => setSetlistItem(song.itemId,{oscCues})} />
        {/key}

        <label class="field notes-field">Notes for the stage
          <textarea class="setlist-notes" rows="3" placeholder="lyrics, cues (CHORUS: scene 2)…"
                    value={song.notes} aria-label={`Stage notes for ${song.name}`}
                    onchange={(e) => setSetlistItem(song.itemId, { notes: e.currentTarget.value })}></textarea>
        </label>

        <div class="song-foot">
          <label class="field" title="A full-rack capture from the library to load for this song">Rig
            <select value={song.rackRecordId} onchange={(e) => setSetlistItem(song.itemId, { rackRecordId: e.currentTarget.value })}>
              <option value="">The current rig</option>
              {#each rackCaptures as record (record.recordId)}
                <option value={record.recordId} disabled={!record.available}>{record.name}</option>
              {/each}
            </select>
          </label>
          <span class="spacer"></span>
          <HostConfirmButton identity={JSON.stringify([song.itemId])} title="Remove this song from the set" aria-label="Remove song"
                             type="button" class="ghost danger" onclick={() => removeSetlistItem(song.itemId)}>Remove song</HostConfirmButton>
        </div>
      </section>
    {/if}
  </div>

  <!-- Before the show: things done to the whole set ------------------------------------------ -->
  {#if songs.length > 0}
    <section class="before-show" aria-label="Before the show">
      <div class="show-head">
        <span class="label">Before the show</span>
        <button type="button" class="ghost" title="Check saved rig references without loading plug-ins or sending MIDI"
                onclick={() => checkSetlistSoundcheck()}>Check setlist</button>
        <button type="button" class="ghost" onclick={onShowMixer}>Mixer</button>
        <span class="field inline" title="Transpose all instrument parts. Backing files retain their original key.">Set transpose
          <ScrubValue value={performance.setlist.transpose ?? 0} min={-24} max={24} step={1} fineStep={1}
            label="Set transpose in semitones" onchange={(transpose) => setSetlistOptions({transpose})} />
        </span>
        <span class="field inline" title="Warm upcoming full-rack captures before they are needed">Preload
          <Segmented options={[{ value: 0, label: 'Off' }, { value: 1, label: 'Next song' }, { value: 2, label: 'Next 2' }]}
                     value={performance.setlist.preloadAhead} label="Preload ahead" testid="setlist-preload"
                     onchange={(preloadAhead) => setSetlistOptions({ preloadAhead })} />
        </span>
      </div>
      {#each songs as item, index (item.itemId)}
        <div class="check-row">
          <span class="check-name" title={item.name}>{index + 1} · {item.name}</span>
          <SetlistSoundcheckRow {item} soundcheck={$hostState.soundcheck} onMeasure={startSoundcheck} onStop={finishSoundcheck} />
        </div>
      {/each}
    </section>
  {/if}
</div>

<style>
  .scene-targets { grid-column:1/-1; display:flex; flex-wrap:wrap; gap:4px; }
  .scene-targets:empty { display:none; }
  .scene-targets span { padding:4px 6px; }
  .accept { outline:1px dashed var(--host-accent); outline-offset:-1px; }
  .song-row.over,.scene-targets .over { background:var(--host-accent-surface,#28473d); outline-style:solid; }
  .songs-page { flex-direction: column; gap: 14px; width: 100%; }
  .songs-grid { display: grid; grid-template-columns: 210px minmax(0, 1fr); gap: 14px; width: 100%; align-items: start; }
  .set, .song, .before-show { border: 1px solid var(--host-line); border-radius: var(--host-radius-panel, 8px); background: var(--host-bg-deep, #12171b); padding: 10px; min-width: 0; }
  .before-show { width: 100%; box-sizing: border-box; display: flex; flex-direction: column; gap: 6px; }
  .set-head, .song-head, .timeline-head, .song-foot, .add-row, .section-editor { display: flex; align-items: center; gap: 10px; flex-wrap: wrap; }
  .set-head { flex-wrap: nowrap; } .set-head button { flex: none; white-space: nowrap; }
  .set-head .label { min-width: 0; overflow: hidden; text-overflow: ellipsis; white-space: nowrap; }
  .set-head, .set-saved { display: flex; align-items: center; justify-content: space-between; margin-bottom: 6px; }
  .label { font: 600 10px var(--host-font-mono, monospace); letter-spacing: .12em; text-transform: uppercase; color: var(--host-text-dim, #6c7783); }
  .hint { font-size: 11px; color: var(--host-text-dim, #6c7783); }
  .spacer { flex: 1; }
  .show-head { display: flex; align-items: center; gap: 10px; flex-wrap: wrap; margin-bottom: 4px; }
  .check-row { display: grid; grid-template-columns: minmax(90px, 180px) minmax(0, 1fr); gap: 10px; align-items: center; }
  .check-name { font-size: 12px; color: var(--host-text-soft, #9aa5b1); overflow: hidden; text-overflow: ellipsis; white-space: nowrap; }
  .song-list { display: flex; flex-direction: column; gap: 2px; }
  .song-row { display: grid; grid-template-columns: 18px minmax(0, 1fr) auto auto 14px; gap: 6px; align-items: center; padding: 7px 8px;
              border-radius: 6px; border: 1px solid transparent; cursor: pointer; }
  .song-row:hover { background: var(--host-surface-hover, #1d252d); }
  .song-row.picked { background: var(--host-accent-surface, #1f3530); border-color: var(--host-accent, #80d8bc); }
  .song-row.dragging { opacity: .5; }
  .song-row.drop-above { box-shadow: inset 0 2px 0 var(--host-accent, #80d8bc); }
  .song-row.drop-below { box-shadow: inset 0 -2px 0 var(--host-accent, #80d8bc); }
  .song-row:focus-visible { outline: 2px solid var(--host-accent-strong, #80d8bc); outline-offset: 1px; }
  .n { font: 11px var(--host-font-mono, monospace); color: var(--host-text-dim, #6c7783); }
  .song-text { display: flex; flex-direction: column; min-width: 0; }
  .song-text b { font-size: 13px; color: var(--host-text, #d6dbe0); overflow: hidden; text-overflow: ellipsis; white-space: nowrap; }
  .song-text small { font-size: 10.5px; color: var(--host-text-dim, #6c7783); overflow: hidden; text-overflow: ellipsis; white-space: nowrap; }
  .chip { font: 600 9.5px var(--host-font-mono, monospace); padding: 1px 6px; border-radius: 8px; border: 1px solid var(--host-line); color: var(--host-text-soft, #9aa5b1); }
  .chip.now { border-color: var(--skin-warn, #b8782a); color: var(--skin-warn, #ffb347); }
  .chip.ready { border-color: var(--skin-on, #2f5a3a); color: var(--skin-on, #8fd19e); }
  .chip.degraded { border-color: var(--skin-warn, #7a5a2a); color: var(--skin-warn, #d9a441); }
  .grip { cursor: grab; color: var(--skin-gridS, #4a5866); font-size: 12px; touch-action: none; user-select: none; }
  .song { display: flex; flex-direction: column; gap: 12px; }
  .field { display: flex; flex-direction: column; gap: 3px; font-size: 11px; color: var(--skin-label, #aab4bd); }
  .field.inline { flex-direction: row; align-items: center; gap: 6px; }
  .name-field input { font-size: 16px; font-weight: 650; width: 220px; }
  .timeline { display: flex; flex-direction: column; gap: 6px; }
  .no-sections { display: flex; align-items: center; gap: 8px; font-size: 13px; color: var(--host-text-soft, #9aa5b1); }
  .setlist-scene { width: 200px; }
  .under { margin-top: 6px; padding: 12px; border: 1px solid var(--host-line); border-radius: 6px; background: var(--host-surface, #171c21); }
  .section-chart { flex-basis: 100%; }
  .section-chart textarea { font-family: monospace; }
  .notes-field textarea { width: 100%; box-sizing: border-box; resize: vertical; font-size: 12px; }
  @media (max-width: 760px) {
    .songs-grid { grid-template-columns: minmax(0, 1fr); }
    .name-field input { width: 100%; }
  }
  .song-transport { display: flex; align-items: center; gap: 10px; margin: 2px 0 10px; }
  .song-transport b { margin-left: 8px; font: 700 19px ui-monospace, 'JetBrains Mono', monospace; font-variant-numeric: tabular-nums; white-space: pre; }
</style>
