<script>
  /**
   * The song: sections across, tracks down. Drag a section to another place, or its right edge for
   * its length; drag a block to another section or track, with Ctrl to copy it. Ctrl+click selects
   * more blocks, and a right click shows what can be done with them. A click opens what you
   * clicked underneath.
   */
  import { barsFromDrag, dropIndex, sceneColour } from '../../utils/songSections.js';
  import { SECTION_NAMES, blockAt, blockPicture, distinctSections, freshName, leadTrack, moveEdit, patternBeats, patternOf, shiftCells } from '../../utils/songGrid.js';
  import { pasteNotes, picking } from '../../utils/notePicks.svelte.js';
  import Playhead from './Playhead.svelte';
  import SongMenu from './SongMenu.svelte';
  import { notesOf } from '../../utils/noteGrid.js';
  import { chordName } from '../../utils/chordBuilder.js';
  import { hostPartTitle } from '../../utils/hostTargetContext.js';
  import { addArrangementItem, addSongSection, copyOfSongSection, copySongBlocks, copySongSection, moveArrangementItem, moveSong, moveSongTrack, removeArrangementItem, setArrangementItem, setSongBlocks } from '../../stores/instrumentHost.js';

  let { performance, song, parts, playing = false, place = null, picked = null, onpick = () => {}, onaddtrack = () => {} } = $props();
  // picked: { kind: 'section', itemId } | { kind: 'track', trackId } | { kind: 'block', trackId, itemId }

  const distinct = $derived(distinctSections(song));
  const lead = $derived(leadTrack(song));
  const colour = (section) => sceneColour(distinct.findIndex((s) => s.sceneId === section.sceneId));
  const beatsPerBar = $derived((performance.transport.numerator * 4) / (performance.transport.denominator || 4) || 4);
  const others = $derived(performance.scenes.filter((s) => !s.songId && !distinct.some((d) => d.sceneId === s.sceneId)));
  const sourceOf = (track) => {
    const part = parts.find((p) => p.partId === track.partId);
    return part ? [hostPartTitle(part), ...(part.effects ?? []).slice(0, 2).map((e) => e.pluginName || e.name)].filter(Boolean).join(' → ') : 'choose an instrument';
  };
  const isPicked = (kind, id, itemId) => picked?.kind === kind && (picked.itemId === id || picked.trackId === id) && (!itemId || picked.itemId === itemId);

  // ---- sections -----------------------------------------------------------------------------
  let head = $state(null);
  let edge = $state(null);      // { itemId, startX, startBars, perBar, bars }
  let moving = $state(null);    // { itemId, from, to, startX, moved }
  const bars = (section) => (edge?.itemId === section.itemId ? edge.bars : section.bars);
  const columns = $derived(`190px ${song.sections.map((s) => `minmax(112px, ${bars(s)}fr)`).join(' ')} 116px`);

  function edgeDown(event, section) {
    event.preventDefault(); event.stopPropagation();
    event.currentTarget.setPointerCapture?.(event.pointerId);
    const width = event.currentTarget.parentElement.getBoundingClientRect().width;
    edge = { itemId: section.itemId, startX: event.clientX, startBars: section.bars, perBar: Math.max(6, width / section.bars), bars: section.bars };
  }
  const edgeMove = (event) => { if (edge) edge = { ...edge, bars: barsFromDrag(edge.startBars, event.clientX - edge.startX, edge.perBar) }; };
  function edgeUp() {
    if (edge && edge.bars !== edge.startBars) setArrangementItem(edge.itemId, { bars: edge.bars }, song.itemId);
    edge = null;
  }
  function sectionDown(event, section, index) {
    if (event.button !== 0) return;
    event.currentTarget.focus({ preventScroll: true });
    event.currentTarget.setPointerCapture?.(event.pointerId);
    moving = { itemId: section.itemId, from: index, to: index, startX: event.clientX, moved: false };
  }
  function sectionMove(event) {
    if (!moving || playing || (!moving.moved && Math.abs(event.clientX - moving.startX) < 6)) return;
    const middles = [...head.querySelectorAll('[data-section]')].filter((_, i) => i !== moving.from)
      .map((el) => { const r = el.getBoundingClientRect(); return r.left + r.width / 2; });
    moving = { ...moving, moved: true, to: dropIndex(middles, event.clientX, -1) };
  }
  function sectionUp() {
    if (!moving) return;
    if (moving.moved && moving.to !== moving.from) moveArrangementItem(moving.itemId, moving.to, song.itemId);
    else if (!moving.moved) openSection(moving.itemId);
    moving = null;
  }
  function sectionKey(event, section, index) {
    if (event.key === 'Enter' || event.key === ' ') { event.preventDefault(); openSection(section.itemId); return; }
    const by = { ArrowLeft: -1, ArrowRight: 1 }[event.key];
    if (!event.altKey || !by || playing) return;
    event.preventDefault();
    moveArrangementItem(section.itemId, Math.max(0, Math.min(song.sections.length - 1, index + by)), song.itemId);
  }
  function add(value) {
    const [how, ...rest] = value.split(':');
    const id = rest.join(':');
    if (how === 'new') addSongSection(song.itemId, freshName(id, song.sections.map((s) => s.name)), ['Intro', 'Bridge', 'Break', 'Outro'].includes(id) ? 4 : 8);
    else if (how === 'again') { const again = distinct.find((s) => s.sceneId === id); addArrangementItem(id, again.name, song.itemId, again.bars); }
    else if (how === 'scene') addArrangementItem(id, undefined, song.itemId, 8);
  }

  // ---- the bars over the sections: point at one and the song goes there, drag to look for it --
  let rulerWidth = $state({});
  const barsUpTo = (index) => song.sections.slice(0, index).reduce((sum, s) => sum + bars(s), 0);
  function numbered(section) {
    const wide = (rulerWidth[section.itemId] ?? 0) / bars(section);
    return [1, 2, 4, 8, 16, 32].find((step) => wide * step >= 26) ?? 64;
  }
  let pointedAt = -1;
  function point(event) {
    const cell = event.type === 'pointerdown' ? event.currentTarget
      : document.elementsFromPoint(event.clientX, event.currentTarget.getBoundingClientRect().top + 4).find((el) => el.dataset?.ruler);
    if (!cell) return;
    const box = cell.getBoundingClientRect(), index = Number(cell.dataset.ruler) - 1;
    const count = song.sections[index].bars;
    const bar = barsUpTo(index) + Math.max(0, Math.min(count - 1, Math.floor(((event.clientX - box.left) / box.width) * count)));
    if (bar === pointedAt) return;
    pointedAt = bar;
    moveSong(song.itemId, { bars: bar });
  }
  function pointDown(event) {
    if (event.button !== 0) return;
    event.currentTarget.setPointerCapture?.(event.pointerId);
    pointedAt = -1;
    point(event);
  }
  const pointMove = (event) => { if (!playing && event.buttons === 1 && pointedAt >= 0) point(event); };

  // ---- blocks -------------------------------------------------------------------------------
  // A cell is { trackId, sceneId }: a section that comes back is one place.
  const same = (a, b) => a.trackId === b.trackId && a.sceneId === b.sceneId;
  const holds = (cells, trackId, sceneId) => cells.some((c) => c.trackId === trackId && c.sceneId === sceneId);
  const clipAt = (cell) => blockAt(performance, cell.sceneId, cell.trackId);
  const rowAt = (cell) => song.tracks.findIndex((t) => t.trackId === cell.trackId);
  const columnAt = (cell) => distinct.findIndex((s) => s.sceneId === cell.sceneId);
  let chosen = $state([]);      // the cells that are selected
  let carry = $state(null);     // { cell, itemId, cells, x, y, ctrl, moved, copy, down, on, to }
  let menu = $state(null);
  let notice = $state('');
  const filled = $derived(chosen.filter((cell) => blockAt(performance, cell.sceneId, cell.trackId)));
  const songId = $derived(song.itemId);      // an id, so an edit keeps what is selected
  $effect(() => { songId; chosen = []; notice = ''; });

  function choose(cells, itemId) {
    chosen = cells;
    notice = '';
    if (cells.length === 1) onpick({ kind: 'block', trackId: cells[0].trackId, itemId: itemId ?? song.sections.find((s) => s.sceneId === cells[0].sceneId).itemId });
  }
  function openSection(itemId) { chosen = []; notice = ''; onpick({ kind: 'section', itemId }); }

  function blockDown(event, track, section) {
    if (event.button !== 0) return;
    event.currentTarget.setPointerCapture?.(event.pointerId);
    event.currentTarget.focus({ preventScroll: true });
    const cell = { trackId: track.trackId, sceneId: section.sceneId };
    carry = { cell, itemId: section.itemId, cells: !clipAt(cell) ? [] : holds(filled, cell.trackId, cell.sceneId) ? [...filled] : [cell],
      x: event.clientX, y: event.clientY, ctrl: event.ctrlKey || event.metaKey, moved: false, copy: false, down: 0, on: 0, to: null };
  }
  function blockMove(event) {
    if (!carry?.cells.length || (!carry.moved && Math.hypot(event.clientX - carry.x, event.clientY - carry.y) < 6)) return;
    const at = document.elementFromPoint(event.clientX, event.clientY)?.closest?.('[data-cell]')?.dataset;
    const over = at && { trackId: at.track, sceneId: at.cell };
    const down = over ? rowAt(over) - rowAt(carry.cell) : 0, on = over ? columnAt(over) - columnAt(carry.cell) : 0;
    carry = { ...carry, moved: true, copy: event.ctrlKey || event.metaKey, down, on, to: down || on ? shiftCells(song, carry.cells, down, on) : null };
  }
  function blockUp(event) {
    if (!carry) return;
    const { cell, itemId, cells, ctrl, moved, down, on, to } = carry;
    carry = null;
    if (!moved && ctrl) {
      if (cells.length) chosen = holds(chosen, cell.trackId, cell.sceneId) ? chosen.filter((c) => !same(c, cell)) : [...filled, cell];
    } else if (!moved) choose([cell], itemId);
    else if (to) {
      setSongBlocks(song.itemId, event.ctrlKey || event.metaKey
        ? { blocks: cells.map((from, i) => ({ ...to[i], clipId: clipAt(from).clipId })) } : moveEdit(performance, song, cells, down, on));
      choose(to);
    }
  }

  // ---- copy and paste: picking.clip holds what was copied last, here or in an editor below -----
  const topLeft = (cells) => [Math.min(...cells.map(rowAt)), Math.min(...cells.map(columnAt))];
  function copyBlocks() {
    if (!filled.length) return false;
    const [top, left] = topLeft(filled);
    copySongBlocks(song.itemId, filled);
    picking.clip = { kind: 'blocks', from: filled.map((cell) => ({ ...cell })),
      cells: filled.map((cell) => ({ trackId: cell.trackId, kind: song.tracks[rowAt(cell)].kind, down: rowAt(cell) - top, on: columnAt(cell) - left })) };
    return true;
  }
  const removeBlocks = () => { if (filled.length) setSongBlocks(song.itemId, { remove: filled }); };
  /** Where what was copied would go: from the selected place on, or null where it does not fit. */
  function places() {
    if (picking.clip?.kind !== 'blocks' || !chosen.length) return null;
    let [top, left] = topLeft(chosen);
    const { from, cells } = picking.clip;
    // Right after copying the originals are still selected: then it goes in the sections after them.
    if (from.length === chosen.length && from.every((cell) => holds(filled, cell.trackId, cell.sceneId))) left += Math.max(...cells.map((c) => c.on)) + 1;
    const to = cells.map((c) => ({ track: song.tracks[top + c.down], section: distinct[left + c.on], c }));
    return to.every(({ track, section, c }) => track?.kind === c.kind && section)
      ? to.map(({ track, section }) => ({ trackId: track.trackId, sceneId: section.sceneId })) : null;
  }
  const canBeSame = () => !!places()?.every((cell, i) => cell.trackId === picking.clip.cells[i].trackId);
  function paste(asSame = false) {
    const { clip } = picking;
    notice = '';
    if (!clip) return;
    if (clip.kind === 'section') { if (!playing) pasteSection(); return; }
    if (clip.kind !== 'blocks') { if (!pasteNotes()) notice = 'Click a block of the same kind first, then paste.'; return; }
    const to = places();
    if (!to) { notice = chosen.length ? 'It does not fit there. Notes go to notes, drums to drums, chords to chords.' : 'Click the place to paste it first.'; return; }
    setSongBlocks(song.itemId, { blocks: to.map((cell, copied) => ({ ...cell, copied, same: asSame })) });
    choose(to);
  }
  function duplicate() {
    if (!filled.length) return;
    const columns = filled.map(columnAt);
    const to = shiftCells(song, filled, 0, Math.max(...columns) - Math.min(...columns) + 1);
    if (!to) { notice = 'There is no section after it. Add one with + Section.'; return; }
    setSongBlocks(song.itemId, { blocks: to.map((cell, i) => ({ ...cell, clipId: clipAt(filled[i]).clipId })) });
    choose(to);
  }

  const openedSection = $derived(picked?.kind === 'section' ? song.sections.find((s) => s.itemId === picked.itemId) ?? null : null);
  const nameFor = (name) => freshName(name, song.sections.map((s) => s.name));
  function copySection() { copySongSection(song.itemId, openedSection.itemId); picking.clip = { kind: 'section', name: openedSection.name }; }
  function removeSection() { removeArrangementItem(openedSection.itemId, song.itemId); onpick(null); }
  function pasteSection() {
    const at = openedSection ? song.sections.indexOf(openedSection) : chosen.length ? song.sections.findLastIndex((s) => s.sceneId === chosen[0].sceneId) : song.sections.length - 1;
    copyOfSongSection(song.itemId, nameFor(picking.clip.name), at + 1);
  }
  const duplicateSection = () => copyOfSongSection(song.itemId, nameFor(openedSection.name), song.sections.indexOf(openedSection) + 1, openedSection.itemId);

  function gridKey(event) {
    if (event.altKey || event.target.closest('select')) return;
    const key = event.key.toLowerCase();
    const does = event.ctrlKey || event.metaKey
      ? (openedSection ? !playing && { c: copySection, x: () => { copySection(); removeSection(); }, v: () => paste(), d: duplicateSection }[key]
        : { c: copyBlocks, x: () => { if (copyBlocks()) removeBlocks(); }, v: () => paste(), d: duplicate,
            a: () => (chosen = song.tracks.flatMap((t) => distinct.map((s) => ({ trackId: t.trackId, sceneId: s.sceneId }))).filter(clipAt)) }[key])
      : key === 'delete' || key === 'backspace' ? (openedSection ? !playing && removeSection : removeBlocks)
      : key === 'escape' && chosen.length > 1 ? () => (chosen = []) : null;
    if (!does) return;
    event.preventDefault();
    event.stopPropagation();
    notice = '';
    does();
  }
  function blockMenu(event, track, section) {
    event.preventDefault();
    carry = null;
    if (!holds(chosen, track.trackId, section.sceneId)) choose([{ trackId: track.trackId, sceneId: section.sceneId }], section.itemId);
    const none = !filled.length;
    menu = { x: event.clientX, y: event.clientY, items: [
      { label: 'Cut', keys: 'Ctrl+X', disabled: none, run: () => { if (copyBlocks()) removeBlocks(); } },
      { label: 'Copy', keys: 'Ctrl+C', disabled: none, run: copyBlocks },
      { label: 'Paste', keys: 'Ctrl+V', disabled: !picking.clip || (picking.clip.kind === 'section' && playing), run: () => paste() },
      { label: 'Paste as the same block', disabled: !canBeSame(), run: () => paste(true) },
      null,
      { label: 'Duplicate to the next section', keys: 'Ctrl+D', disabled: none, run: duplicate },
      { label: 'Delete', keys: 'Del', disabled: none, run: removeBlocks },
    ] };
  }
  function sectionMenu(event, section) {
    event.preventDefault();
    if (playing) return;
    moving = null;
    openSection(section.itemId);
    menu = { x: event.clientX, y: event.clientY, items: [
      { label: 'Cut', keys: 'Ctrl+X', run: () => { copySection(); removeSection(); } },
      { label: 'Copy', keys: 'Ctrl+C', run: copySection },
      { label: 'Paste after this section', keys: 'Ctrl+V', disabled: picking.clip?.kind !== 'section', run: pasteSection },
      null,
      { label: 'Duplicate', keys: 'Ctrl+D', run: duplicateSection },
      { label: 'Delete', keys: 'Del', run: removeSection },
    ] };
  }
  const trackKey = (event, index) => {
    const by = { ArrowUp: -1, ArrowDown: 1 }[event.key];
    if (!event.altKey || !by) return;
    event.preventDefault();
    moveSongTrack(song.itemId, song.tracks[index].trackId, Math.max(0, Math.min(song.tracks.length - 1, index + by)));
  };
  const chordsIn = (pattern) => {
    const lane = pattern?.lanes.find((l) => l.type === 'chord');
    return lane ? notesOf(lane.steps, true).map((n) => chordName(n.pitches)).filter((c, i, all) => c !== all[i - 1]).join(' · ') : '';
  };
</script>

<!-- svelte-ignore a11y_no_noninteractive_element_interactions -->
<div class="wrap" role="group" aria-label="Sections and tracks" data-testid="song-grid" onkeydown={gridKey}>
  <div class="grid" style:grid-template-columns={columns}>
    {#if song.sections.length}
      <div class="row ruler">
        <span></span>
        {#each song.sections as section, index (section.itemId)}
          {@const step = numbered(section)}
          <div class="bars" role="presentation" data-ruler={index + 1} data-testid="song-ruler" title="Click to play from this bar" bind:clientWidth={rulerWidth[section.itemId]}
               onpointerdown={pointDown} onpointermove={pointMove}>
            {#each { length: bars(section) } as _, bar (bar)}
              {#if step < 8 || bar % (step / 4) === 0}<i class:first={bar === 0} style:left={`${(bar / bars(section)) * 100}%`}>{bar % step === 0 ? barsUpTo(index) + bar + 1 : ''}</i>{/if}
            {/each}
            {#if place?.index === index}<Playhead head at={place.progress} />{/if}
          </div>
        {/each}
      </div>
    {/if}
    <div class="row" bind:this={head}>
      <span></span>
      {#each song.sections as section, index (section.itemId)}
        {@const now = playing && performance.arrangement.currentIndex === index}
        <div class="section" class:picked={isPicked('section', section.itemId)} class:now class:missing={section.missing}
             class:moving={moving?.itemId === section.itemId && moving.moved}
             class:before={moving?.moved && moving.to === index && moving.from > index}
             class:after={moving?.moved && moving.to === index && moving.from < index}
             style:--c={colour(section)} data-section data-testid="song-section" role="button" tabindex="0"
             aria-label={`${section.name}, ${bars(section)} bars`} title={playing ? '' : 'Drag to move it · click for its settings'}
             onpointerdown={(e) => sectionDown(e, section, index)} onpointermove={sectionMove} onpointerup={sectionUp}
             onpointercancel={() => (moving = null)} onkeydown={(e) => sectionKey(e, section, index)} oncontextmenu={(e) => sectionMenu(e, section)}>
          <b>{section.name}</b>
          <small>{bars(section)} {bars(section) === 1 ? 'bar' : 'bars'}</small>
          {#if !playing}
            <span class="edge" data-testid="song-section-edge" title="Drag to change its length" role="presentation"
                  onpointerdown={(e) => edgeDown(e, section)} onpointermove={edgeMove} onpointerup={edgeUp} onpointercancel={() => (edge = null)}></span>
          {/if}
        </div>
      {/each}
      {#if !playing}
        <select class="add" data-testid="song-add-section" aria-label="Add a section" value=""
                onchange={(e) => { add(e.currentTarget.value); e.currentTarget.value = ''; }}>
          <option value="">+ Section</option>
          {#if distinct.length}
            <optgroup label="Play again">{#each distinct as s (s.sceneId)}<option value={`again:${s.sceneId}`}>{s.name}</option>{/each}</optgroup>
          {/if}
          <optgroup label="New">{#each SECTION_NAMES as name (name)}<option value={`new:${name}`}>{name}</option>{/each}</optgroup>
          {#if others.length}
            <optgroup label="A scene">{#each others as s (s.sceneId)}<option value={`scene:${s.sceneId}`}>{s.name}</option>{/each}</optgroup>
          {/if}
        </select>
      {/if}
    </div>

    {#each song.tracks as track, row (track.trackId)}
      <div class="row">
        <button type="button" class="track" class:leads={track.trackId === lead?.trackId} class:follows={lead && track.follow !== 'off'} class:picked={isPicked('track', track.trackId)} data-testid="song-track" title={`${track.follow !== 'off' && lead ? 'Follows the chords · ' : ''}Name and instrument · Alt+↑/↓ moves it`}
                onclick={() => { chosen = []; onpick({ kind: 'track', trackId: track.trackId }); }} onkeydown={(e) => trackKey(e, row)}>
          <b>{track.name}</b><small>{track.byHand ? 'You play · ' : ''}{sourceOf(track)}</small>
        </button>
        {#each song.sections as section, index (section.itemId)}
          {@const clip = blockAt(performance, section.sceneId, track.trackId)}
          {@const pattern = patternOf(performance, clip)}
          {@const beats = patternBeats(pattern)}
          {@const across = bars(section) * beatsPerBar}
          {@const chords = track.kind === 'chords' ? chordsIn(pattern) : ''}
          <button type="button" class="cell" class:filled={!!clip} class:chord={track.kind === 'chords'} data-cell={section.sceneId} data-track={track.trackId} data-testid="song-block"
                  class:picked={isPicked('block', track.trackId, section.itemId)} class:chosen={filled.length > 1 && holds(filled, track.trackId, section.sceneId)}
                  class:over={carry?.to && holds(carry.to, track.trackId, section.sceneId)} class:carried={carry?.moved && !carry.copy && holds(carry.cells, track.trackId, section.sceneId)}
                  class:now={playing && performance.arrangement.currentIndex === index && clip}
                  aria-label={`${track.name} in ${section.name}: ${clip ? clip.name : 'empty'}`}
                  oncontextmenu={(e) => blockMenu(e, track, section)}
                  onpointerdown={(e) => blockDown(e, track, section)} onpointermove={blockMove} onpointerup={blockUp} onpointercancel={() => (carry = null)}
                  onclick={(e) => { if (e.detail === 0) choose([{ trackId: track.trackId, sceneId: section.sceneId }], section.itemId); }}>
            {#if clip}
              {#if chords}<b class="chords">{chords}</b>
              {:else}
                <span>{clip.name}</span>
                <svg viewBox={`0 0 ${across} 1`} preserveAspectRatio="none" aria-hidden="true">
                  {#each { length: Math.min(16, Math.ceil(across / beats)) } as _, n (n)}
                    {#each blockPicture(pattern) as r, i (i)}<rect x={n * beats + r.x} y={r.y} width={r.w} height={r.h} opacity={n ? 0.45 : 1} />{/each}
                  {/each}
                </svg>
              {/if}
            {:else}<em>+</em>{/if}
          </button>
        {/each}
      </div>
    {/each}
    {#if place}
      <div class="now-line" style:grid-column={`${place.index + 2} / span 1`}><Playhead at={place.progress} /></div>
    {/if}
  </div>
  <button type="button" class="add-track" data-testid="song-add-track" onclick={onaddtrack}>+ Track</button>
  {#if song.sections.length === 0}<span class="hint">Start with <b>+ Section</b>: an Intro or a Verse. Then click where it crosses a track to write in it.</span>{/if}
  {#if carry?.moved}<span class="hint">{carry.copy ? 'Copy' : 'Move · hold Ctrl to copy'}{carry.cells.length > 1 ? ` · ${carry.cells.length} blocks` : ''}</span>
  {:else if notice}<span class="hint notice" role="status">{notice}</span>
  {:else if filled.length > 1}<span class="hint">{filled.length} blocks selected</span>{/if}
</div>
<SongMenu bind:menu />

<style>
  .wrap { overflow-x: auto; }
  .grid { position: relative; display: grid; gap: 5px; min-width: min-content; user-select: none; }
  .row { display: grid; grid-template-columns: subgrid; grid-column: 1 / -1; }
  .bars { position: relative; height: 24px; cursor: pointer; touch-action: none; }
  .bars:hover { background: #1b232b; }
  .bars i { position: absolute; top: 0; bottom: 0; border-left: 1px solid #46535f; padding-left: 4px; font-style: normal; font-size: 12px; color: var(--skin-label, #98a4ae); pointer-events: none; }
  .bars i.first { border-color: #9fb0be; color: var(--skin-text, #e6edf3); }
  .section { position: relative; height: 46px; box-sizing: border-box; padding: 5px 14px 5px 10px; display: flex; flex-direction: column; justify-content: center; overflow: hidden;
             border-radius: 5px; background: var(--c); color: #0d1115; cursor: grab; touch-action: none; }
  .section b { font-size: 14px; white-space: nowrap; overflow: hidden; text-overflow: ellipsis; }
  .section small { font-size: 12px; }
  .section.picked, :global(.host-workspace.host-workspace) .cell.picked { box-shadow: 0 0 0 3px #79b9ee; }
  .section.now { box-shadow: 0 0 0 3px var(--skin-on, #58d68d); }
  .section.missing { background: #3a4450; color: #d9a441; }
  .section.moving { opacity: .5; }
  .section.before { box-shadow: -4px 0 0 #fff; }
  .section.after { box-shadow: 4px 0 0 #fff; }
  .now-line { position: absolute; inset: 0; grid-row: 1 / auto; pointer-events: none; }
  .edge { position: absolute; right: 0; top: 0; bottom: 0; width: 12px; cursor: ew-resize; touch-action: none; }
  .edge::after { content: ''; position: absolute; right: 4px; top: 12px; bottom: 12px; width: 3px; border-radius: 2px; background: #0d111588; }
  .add { height: 46px; font-size: 13px; }
  .track { height: 48px; text-align: left; display: flex; flex-direction: column; justify-content: center; gap: 1px; padding: 4px 10px; min-width: 0; }
  :global(.host-workspace.host-workspace.host-workspace) .grid .track.leads, :global(.host-workspace.host-workspace.host-workspace) .grid .track.follows { border-left: 4px solid #b99a45; }
  .track b { font-size: 14px; } .track small { font-size: 12px; color: var(--skin-label, #98a4ae); }
  .track b, .track small { max-width: 100%; overflow: hidden; text-overflow: ellipsis; white-space: nowrap; }
  :global(.host-workspace.host-workspace) .track.picked { box-shadow: 0 0 0 2px #79b9ee; }
  :global(.host-workspace.host-workspace) .cell { position: relative; height: 48px; min-width: 0; padding: 5px 8px; display: flex; flex-direction: column; align-items: stretch; justify-content: center; gap: 4px; overflow: hidden;
          text-align: left; touch-action: none; border: 1px dashed #333d47; background: transparent; box-shadow: none; border-radius: 5px; cursor: pointer; }
  :global(.host-workspace.host-workspace) .cell:not(.filled):hover { border-color: #6b7d8d; }
  :global(.host-workspace.host-workspace) .cell.filled { border: 1px solid #3a4651; background: #222b33; cursor: grab; }
  :global(.host-workspace.host-workspace) .cell.filled.chord { background: #2b2a1f; border-color: #5b5130; }
  :global(.host-workspace.host-workspace) .cell.filled.now { background: #28403a; }
  :global(.host-workspace.host-workspace) .cell.over { border: 1px solid #fff; background: #2d3a46; }
  :global(.host-workspace.host-workspace) .cell.chosen { box-shadow: 0 0 0 2px #fff; }
  .cell.carried { opacity: .5; }
  .cell span { font-size: 12px; white-space: nowrap; overflow: hidden; text-overflow: ellipsis; }
  .cell svg { width: 100%; height: 18px; } .cell rect { fill: #9fb3c4; }
  .cell .chords { font-size: 14px; color: #ecd48c; white-space: nowrap; overflow: hidden; text-overflow: ellipsis; }
  .cell em { font-style: normal; font-size: 18px; text-align: center; color: #4c5966; }
  .cell:hover em { color: #cfe0ee; }
  .add-track { height: 34px; margin-top: 6px; padding: 0 14px; font-size: 13px; }
  .hint.notice { color: #f0c98a; }
  .hint { margin-left: 12px; font-size: 13px; color: var(--skin-label, #98a4ae); }
</style>
