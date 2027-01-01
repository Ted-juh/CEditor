<script module>
  // The key the chords are picked from, for as long as HoSTage runs.
  let key = $state({ root: 0, scale: 'major', seventh: false });
  // The same notes can be two chords (Em7 with G lowest is G6): what it was made as wins.
  const madeAs = new Map();
</script>

<script>
  /**
   * The chords of a block, as chords: a box for each, as long as it sounds. Pick them from the key
   * underneath; drag a box to move it and its end to change its length. The one that is picked can
   * be made any other chord.
   */
  import Playhead from './Playhead.svelte';
  import Segmented from '../../components/controls/Segmented.svelte';
  import NoteEditor from './NoteEditor.svelte';
  import PickTool from '../../components/controls/PickTool.svelte';
  import { NotePicks, picking } from '../../utils/notePicks.svelte.js';
  import { CHORD_SHAPES, NOTE_NAMES, buildChord, chordName, chordsOfKey } from '../../utils/chordBuilder.js';
  import { findChord, sameSet } from '../../utils/chordNames.js';
  import { changedSteps, copySteps, coveredBy, notesOf, placeNote, removeNote, roomAt, setLength, starts } from '../../utils/noteGrid.js';

  let { lane, at: place = null, beatsPerBar = 4, onedit = () => {}, onhear = () => {} } = $props();
  const playing = $derived(place === null ? -1 : Math.min(lane.stepCount - 1, Math.floor(place * lane.stepCount)));

  let draft = $state(null);         // the steps while a drag lasts, and until the change is back
  let picked = $state(-1);
  let asNotes = $state(false);
  const steps = $derived(draft ?? lane.steps);
  const chords = $derived(notesOf(steps, true));
  const count = $derived(lane.stepCount);
  const bar = $derived(Math.max(1, Math.round(beatsPerBar * lane.stepsPerBeat)));
  const palette = $derived(chordsOfKey(key.scale, key.root, { seventh: key.seventh, octave: 3 }));
  const current = $derived(chords.find((c) => c.index === picked) ?? null);
  const shape = $derived.by(() => {
    if (!current) return null;
    if (madeAs.has(String(current.pitches))) return madeAs.get(String(current.pitches));
    const { root } = findChord(current.pitches);
    const above = [...new Set(current.pitches.map((n) => (n - root + 120) % 12))].sort((a, b) => a - b);
    const known = CHORD_SHAPES.find((s) => sameSet([...new Set(s.intervals.map((i) => i % 12))].sort((a, b) => a - b), above));
    const low = (Math.min(...current.pitches) - root + 120) % 12;
    const inversion = known ? Math.max(0, known.intervals.map((i) => i % 12).indexOf(low)) : 0;
    // The root's own octave, wherever an inversion put the others.
    const lowest = Math.min(...current.pitches);
    const at = inversion ? lowest - low : current.pitches.find((n) => n % 12 === root) ?? lowest;
    return { root, quality: known?.id ?? '', inversion, at };
  });

  let settle;
  function send(next, from = steps) {
    const edits = changedSteps(from, next, true);
    draft = next;
    if (edits.length) onedit(edits);
    clearTimeout(settle);
    settle = setTimeout(() => { if (!drag && !picks.dragging) draft = null; }, 1500);      // refused: show what is there
  }
  $effect(() => { const now = lane.steps; if (draft && !drag && !picks.dragging && !changedSteps(now, draft, true).length) draft = null; });

  // A picked chord is one note, whose pitch is how far it goes up.
  const picks = new NotePicks({
    kind: 'chords', id: () => lane.laneId, base: () => steps, show: (next) => (draft = next), send, key: (n) => String(n.index),
    notes: () => chords.map((c) => ({ index: c.index, pitch: 0, length: c.length, step: c.step })),
    fits: (n) => n.index >= 0 && n.index < count && n.step.chordNotes.every((p) => p + n.pitch >= 12 && p + n.pitch <= 115),
    perBeat: () => lane.stepsPerBeat, row: () => 0, x: (n) => [n.index / count, (n.index + n.length) / count],
    build: (from, remove, put) => {
      const next = copySteps(from);
      for (const n of remove) removeNote(next, n.index);
      for (const n of [...put].sort((a, b) => a.index - b.index)) placeNote(next, n.index, n.step.chordNotes.map((p) => p + n.pitch), n.length, n.step);
      return next;
    },
    hear: (some) => onhear(some[0].step?.chordNotes.map((p) => p + some[0].pitch) ?? []),
  });
  $effect(() => picks.register());
  const laneId = $derived(lane.laneId);      // an id, so an edit keeps what is selected
  $effect(() => { laneId; picks.clear(); });
  const keep = () => { picks.keys = picked < 0 ? [] : [String(picked)]; };      // the keys are for the chord that is open
  const open = () => { picked = picks.keys.length === 1 ? Number(picks.keys[0]) : -1; };      // and the one selected chord is open
  const at = (event) => { const column = columnAt(event), r = strip.getBoundingClientRect(); return { x: column / count, column, row: (event.clientY - r.top) / r.height, pitch: 0 }; };
  function pressed(event, chord) {
    strip.focus({ preventScroll: true });      // the keys are for these chords now
    if (!picks.down(event, at(event), chord && { index: chord.index, pitch: 0, length: chord.length, step: chord.step })) return false;
    strip.setPointerCapture?.(event.pointerId);
    return true;
  }
  $effect(() => () => clearTimeout(settle));

  /** Puts other notes under the picked chord, or a new chord a bar long after the last one. */
  function use(notes) {
    const next = copySteps(steps);
    if (current) Object.assign(next[current.index], { note: notes[0], chordNotes: [...notes] });
    else {
      const last = chords.at(-1);
      let index = last ? Math.ceil(last.index + last.length - 0.05) : 0;
      if (index >= count) return;
      placeNote(next, index, notes, Math.min(bar, count - index));
    }
    onhear(notes);
    send(next);
  }
  const full = $derived(!current && chords.length > 0 && chords.at(-1).index + chords.at(-1).length >= count - 0.05);
  const change = (fields) => {
    const wanted = { ...shape, ...fields };
    const root = Math.floor(shape.at / 12) * 12 + wanted.root;
    const notes = buildChord({ root, quality: wanted.quality || 'triad', inversion: wanted.inversion });
    madeAs.set(String(notes), { ...wanted, quality: wanted.quality || 'triad', at: root });
    use(notes);
  };
  function octave(by) {
    const notes = current.pitches.map((n) => n + by * 12);
    if (Math.min(...notes) < 12 || Math.max(...notes) > 115) return;
    madeAs.set(String(notes), { ...shape, at: shape.at + by * 12 });
    use(notes);
  }
  function remove() {
    const next = copySteps(steps);
    removeNote(next, picked);
    picked = -1;
    send(next);
  }

  // --- the pointer ---------------------------------------------------------------------------
  let strip = $state(null);
  let drag = null;
  const columnAt = (event) => { const r = strip.getBoundingClientRect(); return ((event.clientX - r.left) / r.width) * count; };
  function down(event, chord, kind) {
    if (event.button !== 0) return;
    event.preventDefault(); event.stopPropagation();
    if (kind === 'move' && pressed(event, chord)) return;
    strip.setPointerCapture?.(event.pointerId);
    drag = { kind, chord, from: copySteps(steps), column: columnAt(event), moved: false };
  }
  function press(event) {
    if (event.button !== 0) return;
    event.preventDefault();
    if (pressed(event, null)) { picked = -1; return; }
    const index = Math.max(0, Math.min(count - 1, Math.floor(columnAt(event))));
    const beat = index - (index % Math.max(1, lane.stepsPerBeat));
    if (coveredBy(steps, beat) >= 0 || starts(steps[beat])) return;
    const next = copySteps(steps);
    const notes = palette[0]?.notes ?? [48, 52, 55];
    placeNote(next, beat, notes, Math.min(bar - (beat % bar), roomAt(steps, beat)));
    picked = beat;
    keep();
    onhear(notes);
    send(next);
  }
  function move(event) {
    if (picks.move(event, at(event)) || !drag) return;
    const by = Math.round(columnAt(event) - drag.column);
    if (!by && !drag.moved) return;
    drag.moved = true;
    const { index, length, pitches } = drag.chord;
    const next = copySteps(drag.from);
    if (drag.kind === 'length') {
      // Into the next chord it pushes that one's start along, so one drag moves the change.
      const end = Math.max(index + 1, Math.min(count, Math.round(index + length) + by));
      const after = notesOf(next, true).find((c) => c.index > index);
      if (after && end > after.index) {
        const left = Math.round(after.index + after.length) - end;
        removeNote(next, after.index);
        if (left >= 1) placeNote(next, end, after.pitches, left, drag.from[after.index]);
      }
      setLength(next, index, end - index);
    } else {
      const to = Math.max(0, Math.min(count - 1, index + by));
      removeNote(next, index);
      placeNote(next, to, pitches, Math.min(length, count - to), drag.from[index]);
      drag.to = to;
    }
    draft = next;
  }
  function up(event) {
    // One picked chord is the one to change underneath.
    if (picks.up(event)) { open(); return; }
    if (!drag) return;
    const done = drag;
    drag = null;
    if (event.type === 'pointercancel') { draft = null; return; }
    if (!done.moved) { picked = picked === done.chord.index && done.kind !== 'length' ? -1 : done.chord.index; keep(); onhear(done.chord.pitches); return; }
    picked = done.to ?? done.chord.index;
    keep();
    send(draft, done.from);
  }
</script>

<div class="chords" data-testid="chord-editor">
  <div class="row">
    <PickTool />
    <span class="label">Key</span>
    <select aria-label="Key" value={key.root} onchange={(e) => (key.root = Number(e.currentTarget.value))}>
      {#each NOTE_NAMES as name, i (i)}<option value={i}>{name}</option>{/each}
    </select>
    <Segmented options={[{ value: 'major', label: 'Major' }, { value: 'minor', label: 'Minor' }]} value={key.scale} label="Scale" testid="chord-key-scale" onchange={(v) => (key.scale = v)} />
    <Segmented options={[{ value: false, label: 'Triads' }, { value: true, label: 'Sevenths' }]} value={key.seventh} label="Chords" testid="chord-sevenths" onchange={(v) => (key.seventh = v)} />
    <div class="palette" data-testid="chord-palette">
      {#each palette as chord (chord.notes[0])}
        <button type="button" disabled={full} class:on={current && chordName(current.pitches) === chordName(chord.notes)} onclick={() => use(chord.notes)}>{chordName(chord.notes)}</button>
      {/each}
    </div>
    <span class="help">{current ? 'Changes the chord you picked' : full ? 'It is full: pick a chord to change it' : 'Adds a bar at the end'}</span>
  </div>

  <div class="marks">
    {#each { length: Math.ceil(count / bar) } as _, i (i)}<span style:left={`${(i * bar / count) * 100}%`}>{i + 1}</span>{/each}
    <Playhead at={place} head />
  </div>
  <!-- svelte-ignore a11y_no_noninteractive_tabindex, a11y_no_noninteractive_element_interactions -->
  <div class="strip" class:select={picking.tool === 'select'} role="group" aria-label="Chords" tabindex="0" bind:this={strip} data-testid="chord-strip" onkeydown={(e) => { if (picks.key(e)) open(); }} onpointerdown={press} onpointermove={move} onpointerup={up} onpointercancel={up}>
    {#each { length: Math.ceil(count / lane.stepsPerBeat) } as _, i (i)}
      <i class:bar={(i * lane.stepsPerBeat) % bar === 0} style:left={`${(i * lane.stepsPerBeat / count) * 100}%`}></i>
    {/each}
    {#each chords as chord (chord.index)}
      <div class="box" class:picked={picked === chord.index} class:many={picks.count > 1 && picks.has({ index: chord.index })} class:playing={playing >= chord.index && playing < chord.index + chord.length} data-testid="chord-box"
           role="button" tabindex="0" aria-label={chordName(chord.pitches)} aria-pressed={picked === chord.index}
           style:left={`${(chord.index / count) * 100}%`} style:width={`${(Math.max(1, chord.length) / count) * 100}%`}
           onpointerdown={(e) => down(e, chord, 'move')}
           onkeydown={(e) => { if (e.key === 'Enter' || e.key === ' ') { e.preventDefault(); picked = chord.index; } else if (e.key === 'Delete') { picked = chord.index; remove(); } }}>
        <b>{chordName(chord.pitches)}</b>
        <span class="edge" role="presentation" onpointerdown={(e) => down(e, chord, 'length')}></span>
      </div>
    {/each}
    {#if picks.box}<i class="pick-box" style:left={`${picks.box.x0 * 100}%`} style:width={`${(picks.box.x1 - picks.box.x0) * 100}%`}></i>{/if}
    {#if picks.spot >= 0}<i class="pick-spot" style:left={`${(picks.spot / count) * 100}%`} style:width={`${100 / count}%`}></i>{/if}
    <Playhead at={place} />
    {#if !chords.length}<em>Click a chord above to start, or click here</em>{/if}
  </div>

  <div class="row picked-row">
    {#if current}
      <span class="label">Chord</span>
      <select aria-label="Root" data-testid="chord-root" value={shape.root} onchange={(e) => change({ root: Number(e.currentTarget.value) })}>
        {#each NOTE_NAMES as name, i (i)}<option value={i}>{name}</option>{/each}
      </select>
      <select aria-label="Kind of chord" data-testid="chord-shape" value={shape.quality} onchange={(e) => change({ quality: e.currentTarget.value, inversion: 0 })}>
        {#if !shape.quality}<option value="">own notes</option>{/if}
        {#each CHORD_SHAPES as s (s.id)}<option value={s.id}>{s.title}</option>{/each}
      </select>
      <span class="label">Lowest note</span>
      <Segmented options={[{ value: 0, label: 'Root' }, { value: 1, label: '3rd' }, { value: 2, label: '5th' }]} value={shape.inversion} label="Lowest note" testid="chord-inversion" onchange={(inversion) => change({ inversion })} />
      <span class="label">Octave</span>
      <button type="button" class="nudge" aria-label="An octave lower" onclick={() => octave(-1)}>−</button>
      <button type="button" class="nudge" aria-label="An octave higher" onclick={() => octave(1)}>+</button>
      <button type="button" data-testid="chord-remove" onclick={remove}>Remove chord</button>
    {:else}
      <span class="label">{picking.notice || (picks.count > 1
        ? `${picks.count} selected · drag or arrow keys move · Ctrl+C, X, V · Ctrl+D repeats · Delete`
        : picking.tool === 'select' ? 'Drag a box round chords · click an empty place to paste there'
        : 'Click a chord to change it · drag to move · drag the end for the length · Shift+drag selects')}</span>
    {/if}
    <span class="gap"></span>
    <button type="button" aria-pressed={asNotes} class:on={asNotes} onclick={() => (asNotes = !asNotes)}>Notes</button>
  </div>
</div>
{#if asNotes}
  <NoteEditor {lane} at={place} selected={picked} onselect={(i) => (picked = i)} {onedit} {onhear} />
{/if}

<style>
  .chords { user-select: none; }
  .row { display: flex; align-items: center; gap: 8px; min-height: 40px; font-size: 13px; flex-wrap: wrap; }
  .label, .help { color: var(--skin-label, #98a4ae); }
  .label:not(:first-child) { margin-left: 8px; }
  select, button { height: 32px; font-size: 13px; }
  button { padding: 0 12px; }
  button.on { border-color: var(--skin-primary, #67abe3); }
  .nudge { width: 32px; padding: 0; font-size: 16px; }
  .gap { flex: 1; }
  .palette { display: flex; gap: 6px; margin-left: 12px; }
  :global(.host-workspace.host-workspace.host-workspace) .chords .palette button { min-width: 72px; height: 38px; font-size: 15px; font-weight: 700; color: #ecd48c; background: #2b2a1f; border-color: #5b5130; }
  :global(.host-workspace.host-workspace.host-workspace) .chords .palette button.on { border-color: #ecd48c; }
  .marks { position: relative; height: 18px; font-size: 12px; font-weight: 700; margin-top: 6px; }
  .marks span { position: absolute; padding-left: 4px; }
  .strip { position: relative; height: 72px; margin-bottom: 8px; border: 1px solid var(--skin-grid, #2c353e); border-radius: 5px; background: var(--skin-bg, #10161c); cursor: pointer; touch-action: none; overflow: hidden; }
  .strip i { position: absolute; top: 0; bottom: 0; border-left: 1px solid #28313a; pointer-events: none; }
  .strip i.bar { border-color: #7d8b98; }
  .strip.select { cursor: default; }
  .strip:focus-visible { outline: 0; }
  .strip .pick-box { z-index: 2; border: 2px dashed #79b9ee; background: rgb(121 185 238 / .13); }
  .strip .pick-spot { border: 1px solid #79b9ee; background: rgb(121 185 238 / .09); }
  .box.many { box-shadow: inset 0 0 0 3px #fff; }
  .strip em { position: absolute; inset: 0; display: grid; place-items: center; font-style: normal; font-size: 13px; color: var(--skin-label, #98a4ae); pointer-events: none; }
  .box { position: absolute; top: 5px; bottom: 5px; box-sizing: border-box; padding: 0 12px; display: flex; align-items: center; border-radius: 5px; overflow: hidden; cursor: grab;
         background: #4a4327; box-shadow: inset 0 0 0 1px #85743c, inset -1px 0 0 1px #10161c; color: #f4e2a4; }
  .box b { font-size: 20px; white-space: nowrap; }
  .box.playing { background: #7a6a30; }
  .box.picked { box-shadow: inset 0 0 0 2px #79b9ee; }
  .edge { position: absolute; right: 0; top: 0; bottom: 0; width: 12px; cursor: ew-resize; }
  .edge::after { content: ''; position: absolute; right: 5px; top: 18px; bottom: 18px; width: 3px; border-radius: 2px; background: #f4e2a488; }
</style>
