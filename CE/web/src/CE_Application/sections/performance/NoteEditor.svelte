<script module>
  // The key you write in, for as long as HoSTage runs: it only chooses which rows are shown.
  let writing = $state({ root: 9, scale: '' });
  let lastLength = 1;
</script>

<script>
  /**
   * The notes of one lane, big enough to hit: a row per pitch, a column per step. A press on an
   * empty place puts a note there, dragging on makes it longer; a press on a note takes it away,
   * dragging it moves it, dragging its end changes its length. A right click picks its step.
   * Select (or Shift) draws a box instead; notePicks.svelte.js does the rest with what is in it.
   */
  import Playhead from './Playhead.svelte';
  import Segmented from '../../components/controls/Segmented.svelte';
  import PickTool from '../../components/controls/PickTool.svelte';
  import { NotePicks, picking } from '../../utils/notePicks.svelte.js';
  import { HOST_SCALES, NOTE_NAMES, noteLabel, chordName } from '../../utils/chordBuilder.js';
  import { notesOf, copySteps, changedSteps, placeNote, removeNote, setLength, lengthOf, coveredBy, pitchesOf, starts, withNotes } from '../../utils/noteGrid.js';

  let { lane, at: place = null, selected = -1, locked = () => false, scrollbar = $bindable(0), degrees = false,
        onedit = () => {}, onselect = () => {}, onhear = () => {} } = $props();

  // degrees: the lane is written as if the chord were C, so those rows say what they are of it.
  const label = (pitch) => { const name = degrees && { 0: 'Root', 4: '3rd', 7: '5th', 11: '7th' }[pitch % 12]; return name ? `${name} ${Math.floor(pitch / 12) - 1}` : noteLabel(pitch); };
  const ROW = 26, KEYS = 64, LOWEST = 21, HIGHEST = 108;      // the 88 keys
  const chord = $derived(lane.type === 'chord');
  const playing = $derived(place === null ? -1 : Math.min(lane.stepCount - 1, Math.floor(place * lane.stepCount)));
  let draft = $state(null);         // the steps while a drag lasts, and until the change is back
  let steps = $derived(draft ?? lane.steps);
  let notes = $derived(notesOf(steps, chord));
  let count = $derived(lane.stepCount);
  let used = $derived(new Set(notes.flatMap((n) => n.pitches)));
  let inKey = $derived((pitch) => !writing.scale || HOST_SCALES[writing.scale].includes((pitch - writing.root + 120) % 12));
  // A note outside the key keeps its row: hiding it would hide something you hear.
  let rows = $derived.by(() => {
    const all = [];
    for (let p = Math.max(HIGHEST, ...used); p >= Math.min(LOWEST, ...used); p -= 1) if (inKey(p) || used.has(p)) all.push(p);
    return all;
  });
  let rowOf = $derived(new Map(rows.map((p, i) => [p, i])));

  // --- where it is scrolled to: the lane's notes in the middle, C3 to C4 when it has none ---------
  let box = $state(null);
  let shownFor = '';
  $effect(() => {
    const key = `${lane.laneId}/${writing.root}/${writing.scale}`;
    if (!box || key === shownFor) return;
    shownFor = key;
    const at = [...used].sort((a, b) => a - b);
    const middle = at.length ? (at[0] + at[at.length - 1]) / 2 : 54;
    const row = Math.max(0, rows.findIndex((p) => p <= middle));
    box.scrollTop = (row + 0.5) * ROW - box.clientHeight / 2;
    scrollbar = box.offsetWidth - box.clientWidth;
  });
  const octave = (up) => box?.scrollBy({ top: (up ? -1 : 1) * ROW * (writing.scale ? HOST_SCALES[writing.scale].length : 12), behavior: 'smooth' });

  // --- the pointer -------------------------------------------------------------------------------
  let drag = null;
  let heard = '';
  function hear(pitches) {
    if (heard === String(pitches)) return;
    heard = String(pitches);
    onhear(pitches);
  }
  const picks = new NotePicks({
    kind: 'notes', id: () => lane.laneId, base: () => steps, show: (next) => (draft = next), send,
    notes: () => notes.flatMap((n) => n.pitches.map((pitch) => ({ index: n.index, pitch, length: n.length, step: n.step }))),
    fits: (n) => n.index >= 0 && n.index < count && n.pitch >= LOWEST && n.pitch <= HIGHEST,
    perBeat: () => lane.stepsPerBeat, row: (pitch) => rowOf.get(pitch) ?? -9, x: (n) => [n.index / count, (n.index + n.length) / count],
    build: (from, remove, put) => withNotes(from, chord, remove, put), hear: (some) => onhear(some.map((n) => n.pitch)),
  });
  $effect(() => picks.register());
  const laneId = $derived(lane.laneId);      // an id, so an edit keeps what is selected
  $effect(() => { laneId; picks.clear(); });
  function at(event) {
    const r = event.currentTarget.getBoundingClientRect();
    const column = ((event.clientX - r.left) / r.width) * count;
    return { column, x: column / count, row: (event.clientY - r.top) / ROW, index: Math.max(0, Math.min(count - 1, Math.floor(column))), width: r.width / count,
      pitch: rows[Math.max(0, Math.min(rows.length - 1, Math.floor((event.clientY - r.top) / ROW)))] };
  }
  function noteAt({ column, pitch, width }) {
    const note = notes.find((n) => n.pitches.includes(pitch) && column >= n.index && column < n.index + Math.max(n.length, 14 / width));
    if (!note) return null;
    const drawn = Math.max(note.length * width, 14);
    return { ...note, edge: (note.index * width + drawn - column * width) < Math.min(11, drawn / 3) };
  }
  let cursor = $state('crosshair');

  function down(event) {
    if (event.button !== 0) return;
    event.preventDefault();
    event.currentTarget.setPointerCapture?.(event.pointerId);
    event.currentTarget.focus({ preventScroll: true });      // the keys are for these notes now
    const p = at(event);
    const hit = noteAt(p);
    if (picks.down(event, p, hit && { ...hit, pitch: p.pitch })) { onselect(-1); return; }
    const from = copySteps(steps);
    if (hit) {
      drag = { kind: hit.edge ? 'length' : 'move', from, note: hit, pitch: p.pitch, column: p.column, moved: false };
      onselect(hit.index);
    } else {
      // In a chord lane a place under or over a chord that sounds there joins it.
      const joins = chord ? (starts(from[p.index]) ? p.index : coveredBy(from, p.index)) : -1;
      drag = { kind: joins >= 0 ? 'join' : 'new', from, index: joins >= 0 ? joins : p.index, column: p.column, moved: false };
      onselect(drag.index);
      move(event);
    }
    if (hit) hear(hit.pitches);
  }

  function move(event) {
    const p = at(event);
    if (picks.move(event, p)) return;
    if (!drag) { const hit = noteAt(p); cursor = hit?.edge ? 'ew-resize' : hit ? 'grab' : picking.tool === 'select' ? 'default' : 'crosshair'; return; }
    const next = copySteps(drag.from);
    if (drag.kind === 'new') {
      const length = p.index > drag.index ? p.index - drag.index + 1 : drag.moved ? 1 : lastLength;
      if (p.index > drag.index) drag.moved = true;
      placeNote(next, drag.index, [p.pitch], length);
      hear([p.pitch]);
    } else if (drag.kind === 'join') {
      const have = pitchesOf(next[drag.index], true);
      next[drag.index].chordNotes = [...new Set([...have, p.pitch])].sort((a, b) => a - b).slice(0, 16);
      hear(next[drag.index].chordNotes);
    } else if (drag.kind === 'length') {
      const length = Math.max(1, Math.round(p.column - drag.note.index));
      if (!drag.moved && Math.abs(p.column - drag.column) * p.width < 4) return;
      drag.moved = true;
      setLength(next, drag.note.index, length);
    } else {
      const by = Math.round(p.column - drag.column);
      const index = Math.max(0, Math.min(count - 1, drag.note.index + by));
      if (!drag.moved && index === drag.note.index && p.pitch === drag.pitch) return;
      drag.moved = true;
      drag.to = index;
      const length = lengthOf(drag.from, drag.note.index);
      const pitches = [...new Set(drag.note.pitches.map((q) => (q === drag.pitch ? p.pitch : q)))];
      removeNote(next, drag.note.index);
      placeNote(next, index, pitches, length, drag.from[drag.note.index]);
      hear(pitches);
    }
    draft = next;
  }

  let settle;
  /** What is shown is what the program has or is about to have, so an edit is measured from it. */
  function send(next, from = steps) {
    const edits = changedSteps(from, next, chord);
    draft = next;
    if (edits.length) onedit(edits);
    clearTimeout(settle);
    settle = setTimeout(() => { if (!drag && !picks.dragging) draft = null; }, 1500);      // refused: show what is there
  }
  function up(event) {
    if (picks.up(event)) return;
    if (!drag) return;
    heard = '';
    const done = drag;
    drag = null;
    if (event.type === 'pointercancel') { draft = null; return; }
    let next = draft;
    if (done.kind === 'move' && !done.moved) {
      next = copySteps(done.from);
      const left = done.note.pitches.filter((q) => q !== done.pitch);
      if (left.length) Object.assign(next[done.note.index], { chordNotes: left, note: left[0] });
      else removeNote(next, done.note.index);
    }
    if (!next || !changedSteps(done.from, next, chord).length) { draft = null; return; }
    if (done.kind === 'new' || done.kind === 'length') lastLength = Math.max(1, Math.round(lengthOf(next, done.index ?? done.note.index)));
    onselect(done.kind === 'move' && !starts(next[done.to ?? done.note.index]) ? -1 : done.to ?? done.index ?? done.note.index);
    send(next, done.from);
  }
  // The change is back from the program: its steps are the ones to show.
  $effect(() => { const now = lane.steps; if (draft && !drag && !picks.dragging && !changedSteps(now, draft, chord).length) draft = null; });
  $effect(() => () => clearTimeout(settle));
  let beats = $derived(Array.from({ length: Math.ceil(count / lane.stepsPerBeat) }, (_, i) => i));
</script>

<div class="notes" data-testid={`note-editor-${lane.laneId}`}>
  <div class="tools">
    <PickTool />
    <span class="label">Key</span>
    <Segmented options={[{ value: '', label: 'All notes' }, { value: 'major', label: 'Major' }, { value: 'minor', label: 'Minor' }]}
               value={writing.scale} label="Notes to show" testid="note-editor-scale" onchange={(v) => (writing.scale = v)} />
    {#if writing.scale}
      <select aria-label="Key" value={writing.root} onchange={(e) => (writing.root = Number(e.currentTarget.value))}>
        {#each NOTE_NAMES as name, i (i)}<option value={i}>{name}</option>{/each}
      </select>
    {/if}
    <span class="help">{picking.notice || (picks.count
      ? `${picks.count} selected · drag or arrow keys move · Ctrl+C, X, V · Ctrl+D repeats · Delete`
      : picking.tool === 'select' ? 'Drag a box round notes · click an empty place to paste there'
      : 'Click to add or remove · drag to move · drag the end for the length · Shift+drag selects')}</span>
    <button type="button" title="Up an octave" aria-label="Up an octave" onclick={() => octave(true)}>▲</button>
    <button type="button" title="Down an octave" aria-label="Down an octave" onclick={() => octave(false)}>▼</button>
  </div>

  <div class="ruler" style:padding-left={`${KEYS}px`} style:padding-right={`${scrollbar}px`}>
    <div class="marks">
      {#each beats as beat (beat)}
        <span class:bar={beat % 4 === 0} style:left={`${(beat * lane.stepsPerBeat / count) * 100}%`}>{beat % 4 === 0 ? Math.floor(beat / 4) + 1 : `${Math.floor(beat / 4) + 1}.${beat % 4 + 1}`}</span>
      {/each}
      <Playhead at={place} head />
    </div>
    {#if chord}
      <div class="chords">
        {#each notes as note (note.index)}
          <span style:left={`${(note.index / count) * 100}%`} style:width={`${(Math.max(1, note.length) / count) * 100}%`}><b>{chordName(note.pitches)}</b></span>
        {/each}
      </div>
    {/if}
  </div>

  <div class="scroll" bind:this={box}>
    <div class="sheet" style:height={`${rows.length * ROW}px`}>
      <div class="keys" style:width={`${KEYS}px`}>
        {#each rows as pitch (pitch)}
          <!-- svelte-ignore a11y_no_static_element_interactions -->
          <span class="key" class:black={[1, 3, 6, 8, 10].includes(pitch % 12)} class:out={!inKey(pitch)} style:height={`${ROW}px`} title="Press to hear it"
                onpointerdown={(e) => { e.preventDefault(); onhear([pitch]); }}>{label(pitch)}</span>
        {/each}
      </div>
      <!-- svelte-ignore a11y_no_static_element_interactions -->
      <!-- svelte-ignore a11y_no_noninteractive_tabindex -->
      <div class="grid" data-testid={`piano-roll-${lane.laneId}`} style:cursor={cursor} tabindex="0" onkeydown={(e) => picks.key(e)}
           onpointerdown={down} onpointermove={move} onpointerup={up} onpointercancel={up}
           oncontextmenu={(e) => { e.preventDefault(); const p = at(e); onselect(noteAt(p)?.index ?? p.index); }}>
        {#each rows as pitch, i (pitch)}
          <i class="lane-row" class:black={writing.scale ? false : [1, 3, 6, 8, 10].includes(pitch % 12)}
             class:root={pitch % 12 === (writing.scale ? writing.root : 0)} class:out={!inKey(pitch)} style:top={`${i * ROW}px`} style:height={`${ROW}px`}></i>
        {/each}
        {#each { length: count } as _, i (i)}
          <i class="step-line" class:beat={i % lane.stepsPerBeat === 0} class:bar={i % (lane.stepsPerBeat * 4) === 0}
             class:playing={playing === i} class:selected={selected === i || picks.spot === i} class:locked={locked(i)}
             style:left={`${(i / count) * 100}%`} style:width={`${100 / count}%`}></i>
        {/each}
        {#each notes as note (note.index)}
          {#each note.pitches as pitch (pitch)}
            <span class="note" class:playing={playing >= note.index && playing < note.index + note.length} class:selected={selected === note.index} class:picked={picks.has({ index: note.index, pitch })}
                  data-testid="note" style:left={`${(note.index / count) * 100}%`} style:width={`${(note.length / count) * 100}%`}
                  style:top={`${rowOf.get(pitch) * ROW + 2}px`} style:height={`${ROW - 4}px`} style:--loud={0.5 + note.step.velocity / 254}><b>{label(pitch)}</b></span>
          {/each}
        {/each}
        {#if picks.box}<i class="pick-box" style:left={`${picks.box.x0 * 100}%`} style:width={`${(picks.box.x1 - picks.box.x0) * 100}%`} style:top={`${picks.box.y0 * ROW}px`} style:height={`${(picks.box.y1 - picks.box.y0) * ROW}px`}></i>{/if}
        <Playhead at={place} />
      </div>
    </div>
  </div>
</div>

<style>
  .notes { user-select: none; }
  .tools { display: flex; align-items: center; gap: 8px; margin: 4px 0 8px; font-size: 13px; }
  .tools > button { width: 32px; height: 32px; padding: 0; }
  .tools select { height: 32px; font-size: 13px; }
  .label, .help { color: var(--skin-label, #98a4ae); }
  .help { flex: 1; text-align: right; overflow: hidden; text-overflow: ellipsis; white-space: nowrap; }
  .marks { position: relative; height: 18px; font-size: 12px; color: var(--skin-label, #98a4ae); }
  .marks span { position: absolute; padding-left: 4px; }
  .marks .bar { color: var(--skin-text, #d9e0e6); font-weight: 700; }
  .chords { position: relative; height: 28px; margin-bottom: 4px; }
  .chords span { position: absolute; top: 0; bottom: 0; padding-right: 2px; }
  .chords b { display: flex; align-items: center; height: 100%; padding: 0 8px; overflow: hidden; white-space: nowrap; font-size: 14px;
              border-radius: 4px; background: #2b2a1f; border: 1px solid #5b5130; color: #ecd48c; }
  .scroll { height: clamp(290px, calc(100vh - 715px), 620px); overflow-y: scroll; border: 1px solid var(--skin-grid, #2c353e); border-radius: 5px; background: var(--skin-bg, #10161c); }
  .sheet { display: flex; }
  .keys { flex: none; }
  .key { display: flex; align-items: center; justify-content: flex-end; padding-right: 8px; box-sizing: border-box; font-size: 13px; font-weight: 600;
         background: #c3c9ce; color: #14181b; border-bottom: 1px solid #8b949c; cursor: pointer; touch-action: none; }
  .key.black { background: #23292f; color: #c3c9ce; border-color: #14181b; }
  .key.out { background: #4a3a24; color: #f0c98a; }
  .key:active { background: var(--skin-primary, #67abe3); color: #fff; }
  .grid { position: relative; flex: 1; touch-action: none; }
  .lane-row { position: absolute; left: 0; right: 0; box-sizing: border-box; border-bottom: 1px solid #0c1014; background: var(--skin-card, #1b2127); }
  .lane-row.black { background: #151a1f; }
  .lane-row.root { background: #242d35; }
  .lane-row.out { background: #2a2217; }
  .step-line { position: absolute; top: 0; bottom: 0; box-sizing: border-box; border-left: 1px solid #28313a; pointer-events: none; }
  .step-line.beat { border-color: #46535f; }
  .step-line.bar { border-color: #7d8b98; }
  .step-line.locked { box-shadow: inset 0 3px var(--skin-bar, #d7863b); }
  .step-line.selected { background: rgb(121 185 238 / .09); }
  .step-line.playing { background: rgb(156 208 247 / .2); }
  .note { position: absolute; box-sizing: border-box; padding-right: 2px; min-width: 14px; pointer-events: none; }
  .note b { display: flex; align-items: center; height: 100%; padding: 0 6px; overflow: hidden; white-space: nowrap; border-radius: 4px; font-size: 12px; font-weight: 600; color: #0d1a26;
            background: color-mix(in srgb, var(--skin-primary, #67abe3) calc(var(--loud) * 100%), #1b2a38); box-shadow: inset -4px 0 rgb(255 255 255 / .28); }
  .note.selected b { outline: 2px solid #e9f4ff; outline-offset: -1px; }
  .note.picked b { background: #fff; outline: 2px solid #79b9ee; outline-offset: -1px; }
  .pick-box { position: absolute; z-index: 2; box-sizing: border-box; border: 2px dashed #79b9ee; background: rgb(121 185 238 / .13); pointer-events: none; }
  .grid:focus-visible { outline: 0; }
  .note.playing:not(.picked) b { background: #b9e0ff; }
</style>
