<script module>
  import { hostBackend, hostInitialisationData } from '../../shared/hostBridge.js';
  const nativeView = hostInitialisationData()?.hostKeyboardView;
  let savedView = nativeView?.[0];
</script>

<script>
  /**
   * HostKeyboard.svelte — the one keyboard on screen, in two sizes.
   *
   * PLAY: a selectable span of playable keys, four octaves by default. The host had no way to
   * make a sound without a
   * hardware MIDI keyboard plugged in, which made "load a synth and hear it" impossible on a
   * laptop lid. This strip sends notes through the SAME native path hardware MIDI takes (the
   * player's collector, ahead of the graph), so zones, splits, the event chain and the arp all
   * apply — auditioning here is auditioning what a keyboard would play, not a side door
   * around the routing. Velocity comes from WHERE a key is pressed — toward the top is soft,
   * the bottom edge is hard — because a mouse has no aftertouch and a fixed velocity makes
   * every synth sound like an organ. The computer keyboard plays too: A W S E D F T G Y H U J
   * K, the layout every DAW taught, with Z and X shifting octaves.
   *
   * RANGE: the same keyboard grown to all 128 keys, and the keys themselves say where a part
   * plays. The pressed part's keys take its colour; its two edges are tabs on the rim above
   * the keys, dragged to move an edge, with the strip between them dragged to move the whole
   * range. Editing lives on the rim because dragging across the keys plays them, and it
   * should keep doing that — you can hear which side of a split a key falls on. Every other
   * part is a thin band along the top of the keys it covers, stacked where they overlap, so a
   * six-way split reads as six bands on one keyboard rather than six lanes; click a band to
   * switch to that part. A drag paints entirely locally; releasing it sends one persistent
   * command. No native or plug-in work is allowed between the pointer and its pixels.
   *
   * There used to be a second keyboard for this under the rack, linear in semitones, which
   * never lined up with the piano above it. One keyboard, one geometry (pianoGeometry.js).
   */
  import { hardwareKeyboardNotes } from '../stores/hostMeters.js';
  import { rackPlacement } from '../utils/rackPlacement.js';
  import { onDestroy } from 'svelte';
  import { hostNote, hostState, hostKeyboardMode, showKeyboardPlay, showPartRange,
           setPartMidiRules, partColor, hostCanvasDrag, loadInstrument, loadLibraryRecord } from '../stores/instrumentHost.js';
  import { FULL_KEYBOARD, MAX_COMPLETE_OCTAVES, isBlack, noteName, whiteCount,
           noteAtFraction, zoneExtent, maxPlayBaseOctave, playKeyboardRange,
           playKeyboardWidthPercent }
    from '../utils/pianoGeometry.js';

  let { practiceKeyColour = null, practiceContact = null, practiceSelected = null, practiceRange = null, practiceRig = [], practiceFeedback = null } = $props();
  const count = savedView?.playOctaves;
  const initialCount = count === FULL_KEYBOARD ||
    (Number.isInteger(count) && count >= 1 && count <= MAX_COMPLETE_OCTAVES) ? count : 4;
  let playOctaves = $state(initialCount);
  const maxSavedBase = maxPlayBaseOctave(initialCount === FULL_KEYBOARD ? 1 : initialCount);
  let baseOctave = $state(Math.max(-1, Math.min(maxSavedBase,
    Number.isInteger(savedView?.baseOctave) ? savedView.baseOctave : 4)));
  const PLAY_OCTAVE_OPTIONS = Array.from({ length: MAX_COMPLETE_OCTAVES }, (_, i) => i + 1);

  let mode = $derived(practiceRange ? 'play' : $hostKeyboardMode.mode);
  let parts = $derived($hostState.rack.parts);
  let rangeIndex = $derived(parts.findIndex((p) => p.partId === $hostKeyboardMode.partId));
  let rangePart = $derived(rangeIndex >= 0 ? parts[rangeIndex] : null);
  let rangeColor = $derived(partColor(Math.max(0, rangeIndex)));
  // The other parts, with their rack index (which is their colour) and a band row each.
  let others = $derived(parts.map((part, index) => ({ part, index }))
                             .filter(({ part }) => part.partId !== $hostKeyboardMode.partId));

  // The keys on screen: [low, high], and the white keys among them in order, each with the
  // sharp that rides its right-hand seam (or -1 when there is none, or it is out of range).
  let playRange = $derived(practiceRange || playKeyboardRange(baseOctave, playOctaves));
  let low = $derived(mode === 'range' ? 0 : playRange.low);
  let high = $derived(mode === 'range' ? 127 : playRange.high);
  let playWidth = $derived(practiceRange ? 100 : playKeyboardWidthPercent(playOctaves));
  let maxBaseOctave = $derived(maxPlayBaseOctave(playOctaves));
  let whites = $derived(whiteCount(low, high));
  let slots = $derived.by(() => {
    const out = [];
    for (let n = low; n <= high; n += 1)
      if (!isBlack(n)) out.push({ note: n, sharp: n + 1 <= high && isBlack(n + 1) ? n + 1 : -1 });
    return out;
  });
  // Keep the pointer's value on the browser side while dragging. The full native state is a
  // deliberately expensive snapshot and must not sit between the pointer and its pixels.
  let rangeDraft = $state(null);
  let displayedRange = $derived(rangeDraft?.partId === rangePart?.partId ? rangeDraft : rangePart);
  let extent = $derived(displayedRange
    ? zoneExtent(displayedRange.keyLow, displayedRange.keyHigh, low, high) : null);

  const covers = (part, note) => note >= part.keyLow && note <= part.keyHigh;
  const inRange = (note) => mode === 'range' && displayedRange != null && covers(displayedRange, note);
  let placing = $derived(['instrument','sound'].includes($hostCanvasDrag.kind) && !$hostState.stageLocked);
  let dropHint = $state('');
  const bandsOn = (note) => placing ? parts.map((part,index) => ({part,index})).filter(({part}) => covers(part,note))
    : mode === 'range' ? others.filter(({ part }) => covers(part, note)) : [];
  function keyboardDrop(event, key, layerId = '') {
    if (!placing) return;
    event.stopPropagation();
    const plan = rackPlacement(parts, key, $hostCanvasDrag.category || '', layerId, event.shiftKey);
    if (!plan) { dropHint = 'This split would leave a part with no keys. Drop on a band to layer.'; return; }
    event.preventDefault();
    event.dataTransfer.dropEffect = 'copy';
    const names = plan.changes.map(change => partLabel(parts.find(part => part.partId === change.id)));
    dropHint = (plan.layerId ? 'Layer' : 'Split') + ' · ' + noteName(plan.low) + '–' + noteName(plan.high)
      + (names.length ? ' from ' + names.join(', ') : '') + (layerId ? '' : ' · Shift to flip');
    if (event.type === 'drop') {
      const drag = $hostCanvasDrag;
      if (drag.kind === 'instrument') loadInstrument('', drag.id, plan);
      else loadLibraryRecord(drag.id, 'add', '', plan);
      hostCanvasDrag.set({kind:'', id:'', label:''});
      dropHint = '';
    }
  }

  const KEYMAP = { a: 0, w: 1, s: 2, e: 3, d: 4, f: 5, t: 6, g: 7, y: 8, h: 9, u: 10, j: 11, k: 12 };
  const noteAt = (octave, semitone) => Math.min(127, Math.max(0, (octave + 1) * 12 + semitone));

  // --- playing -------------------------------------------------------------------------
  let pressed = $state(new Set());
  const heldSources = new Map();
  let mouseNote = -1;
  let mouseDown = false;

  function refreshPressed() {
    pressed = new Set(heldSources.values());
  }

  function press(source, note, velocity) {
    const previous = heldSources.get(source);
    if (previous === note) return;
    if (previous !== undefined) release(source);
    const alreadyHeld = [...heldSources.values()].includes(note);
    heldSources.set(source, note);
    refreshPressed();
    if (!alreadyHeld) hostNote(note, velocity, true);
  }

  function release(source) {
    const note = heldSources.get(source);
    if (note === undefined) return;
    heldSources.delete(source);
    const stillHeld = [...heldSources.values()].includes(note);
    refreshPressed();
    if (!stillHeld) hostNote(note, 0, false);
  }

  function releaseAll() {
    const notes = new Set(heldSources.values());
    heldSources.clear();
    pressed = new Set();
    mouseDown = false;
    mouseNote = -1;
    for (const note of notes) hostNote(note, 0, false);
  }

  function visibilityChanged() {
    if (document.hidden) releaseAll();
  }

  function velocityFrom(event) {
    const rect = event.currentTarget.getBoundingClientRect();
    const y = (event.clientY - rect.top) / rect.height;
    return Math.round(30 + Math.min(1, Math.max(0, y)) * 97);
  }

  function keyDown(note, event) {
    mouseDown = true;
    mouseNote = note;
    press('mouse', note, velocityFrom(event));
  }

  function keyEnter(note, event) {
    if (!mouseDown) return;
    if (mouseNote >= 0 && mouseNote !== note) release('mouse');
    mouseNote = note;
    press('mouse', note, velocityFrom(event));
  }

  function mouseUp() {
    mouseDown = false;
    if (mouseNote >= 0) release('mouse');
    mouseNote = -1;
  }

  function typeDown(event) {
    if (event.repeat || event.target.closest('input, textarea, select, [contenteditable]')) return;
    const key = event.key.toLowerCase();
    if (key === 'escape' && mode === 'range') { cancelRangeDrag(); showKeyboardPlay(); return; }
    if (key === 'z') { shiftOctave(-1); return; }
    if (key === 'x') { shiftOctave(1); return; }
    if (key in KEYMAP) press(`key:${event.code || key}`, noteAt(baseOctave, KEYMAP[key]), 100);
  }

  function typeUp(event) {
    const key = event.key.toLowerCase();
    if (key in KEYMAP) release(`key:${event.code || key}`);
  }

  function saveKeyboardView() {
    savedView = { baseOctave, playOctaves };
    if (nativeView) hostBackend().emitEvent('saveHostKeyboardView', savedView);
  }

  function shiftOctave(amount) {
    if (playOctaves === FULL_KEYBOARD) return;
    baseOctave = Math.max(-1, Math.min(maxBaseOctave, baseOctave + amount));
    saveKeyboardView();
  }

  function setPlayOctaves(value) {
    playOctaves = value === FULL_KEYBOARD ? FULL_KEYBOARD : Number(value);
    if (playOctaves !== FULL_KEYBOARD)
      baseOctave = Math.min(baseOctave, maxPlayBaseOctave(playOctaves));
    saveKeyboardView();
  }

  // --- the range, on the rim -------------------------------------------------------------
  // Which handle while a drag is live; grabOffset keeps a middle-drag anchored to the key it
  // started on instead of snapping the range's left edge to the pointer.
  let rimEl = $state(null);
  let drag = $state(null);

  $effect(() => {
    // Keep the optimistic drawing after pointer-up until the committed native snapshot arrives.
    if (!drag && rangeDraft) {
      if (rangePart?.partId !== rangeDraft.partId
          || (rangePart.keyLow === rangeDraft.keyLow && rangePart.keyHigh === rangeDraft.keyHigh))
        rangeDraft = null;
    }
  });

  function keyAtClientX(clientX) {
    const rect = rimEl.getBoundingClientRect();
    return noteAtFraction((clientX - rect.left) / rect.width, low, high);
  }

  function beginDrag(event, handle) {
    if (!rangePart) return;
    event.preventDefault();
    event.stopPropagation();
    // A second gesture may begin before the first one's native acknowledgement arrives.
    // Continue from what is visibly on screen, not from the older store snapshot.
    const start = displayedRange?.partId === rangePart.partId ? displayedRange : rangePart;
    rangeDraft = {
      partId: rangePart.partId,
      keyLow: start.keyLow,
      keyHigh: start.keyHigh,
    };
    drag = {
      handle,
      partId: rangePart.partId,
      grabOffset: keyAtClientX(event.clientX) - start.keyLow,
    };
    rimEl.setPointerCapture?.(event.pointerId);
  }

  function moveDrag(event) {
    if (!drag || !rangeDraft || rangeDraft.partId !== rangePart?.partId) {
      drag = null;
      rangeDraft = null;
      return;
    }
    const key = keyAtClientX(event.clientX);
    let nextLow = rangeDraft.keyLow;
    let nextHigh = rangeDraft.keyHigh;

    if (drag.handle === 'low') {
      nextLow = Math.min(key, rangeDraft.keyHigh);
    } else if (drag.handle === 'high') {
      nextHigh = Math.max(key, rangeDraft.keyLow);
    } else {
      const width = rangeDraft.keyHigh - rangeDraft.keyLow;
      const next = Math.max(0, Math.min(127 - width, key - drag.grabOffset));
      nextLow = next;
      nextHigh = next + width;
    }

    if (nextLow === rangeDraft.keyLow && nextHigh === rangeDraft.keyHigh) return;
    rangeDraft = { ...rangeDraft, keyLow: nextLow, keyHigh: nextHigh };
  }

  function endDrag() {
    if (!drag || !rangeDraft) return;
    const final = rangeDraft;
    drag = null;
    // This is the only native command in the entire gesture.
    setPartMidiRules(final.partId, { keyLow: final.keyLow, keyHigh: final.keyHigh });
  }

  function cancelRangeDrag() {
    if (!drag) return;
    drag = null;
    rangeDraft = null;
  }

  const pct = (fraction) => `${(fraction * 100).toFixed(3)}%`;
  const partLabel = (part) => part.pluginName || (part.hardware ? part.midiOutputName || 'hardware' : 'empty');

  onDestroy(releaseAll);
</script>

<svelte:window onmouseup={mouseUp} onkeydown={typeDown} onkeyup={typeUp} onblur={releaseAll} />
<svelte:document onvisibilitychange={visibilityChanged} />

<div class="host-keyboard" class:practice={!!practiceRange} class:range={mode === 'range'} data-testid="host-keyboard" data-mode={mode}>
  {#if !practiceRange}<div class="side">
    {#if mode === 'play'}
      <div class="play-controls">
        <div class="octave-controls">
          <button type="button" title="Octave up (X)" aria-label="Octave up"
                  disabled={playOctaves === FULL_KEYBOARD || baseOctave >= maxBaseOctave}
                  onclick={() => shiftOctave(1)}>+</button>
          <span class="octave-label" title="Keys A–K play from this octave; Z and X shift it. Press low on a key for a harder hit.">C{baseOctave}</span>
          <button type="button" title="Octave down (Z)" aria-label="Octave down"
                  disabled={playOctaves === FULL_KEYBOARD || baseOctave <= -1}
                  onclick={() => shiftOctave(-1)}>−</button>
        </div>
        <label class="octave-amount" title="Number of visible octaves. Four keeps the normal key size; shorter keyboards are centred and longer keyboards shrink to fit.">
          <span>Octaves</span>
          <select aria-label="Visible octaves" value={playOctaves}
                  onchange={(event) => setPlayOctaves(event.currentTarget.value)}>
            {#each PLAY_OCTAVE_OPTIONS as count}
              <option value={count}>{count}</option>
            {/each}
            <option value={FULL_KEYBOARD}>Full</option>
          </select>
        </label>
      </div>
    {:else}
      <button type="button" class="mode-back" data-testid="host-keyboard-play"
              title="Back to the playable keyboard (Esc). Drag the tabs on the rim to set the range, the strip between them to move it; click a band on the keys to edit another part."
              onclick={() => { cancelRangeDrag(); showKeyboardPlay(); }}>Play</button>
      <span class="range-for" style={`--part-color:${rangeColor}`}>
        {rangePart && displayedRange ? `${partLabel(rangePart)} · ${noteName(displayedRange.keyLow)}–${noteName(displayedRange.keyHigh)}` : 'Key ranges'}
      </span>
    {/if}
  </div>{/if}

  <div class="strip">
    {#if mode === 'range'}
      <!-- The rim: where the range is edited, so the keys underneath stay playable. -->
      <!-- svelte-ignore a11y_no_static_element_interactions -->
      <div class="rim" bind:this={rimEl} data-testid="host-key-rim"
           onpointermove={moveDrag} onpointerup={endDrag} onpointercancel={cancelRangeDrag}>
        {#if rangePart && displayedRange && extent}
          <!-- svelte-ignore a11y_no_static_element_interactions -->
          <div class="range-strip" data-testid="key-range-strip"
               style={`left:${pct(extent.left)};width:${pct(extent.width)};--part-color:${rangeColor}`}
               title={`${partLabel(rangePart)} · ${noteName(displayedRange.keyLow)}–${noteName(displayedRange.keyHigh)} — drag to move, drag a tab to resize`}
               onpointerdown={(e) => beginDrag(e, 'move')}>
            <span class="tab low" data-testid="key-range-low" title="Drag: lowest key"
                  onpointerdown={(e) => beginDrag(e, 'low')}></span>
            <span class="tab high" data-testid="key-range-high" title="Drag: highest key"
                  onpointerdown={(e) => beginDrag(e, 'high')}></span>
          </div>
        {/if}
      </div>
    {/if}

    {#if placing}<div class="drop-guide-slot"><div class="drop-guide">{dropHint || 'Drop on a key to split or on a part band to layer'}</div></div>{/if}
    <div class="keys" role="presentation"
         style:width={mode === 'play' ? `${playWidth}%` : '100%'}>
      {#each slots as slot (slot.note)}
        <div class="white-slot">
          <button type="button" class="piano-key white" class:down={pressed.has(slot.note) || $hardwareKeyboardNotes.includes(slot.note)}
                  class:contact={practiceContact?.has(slot.note)}
                  class:picked={practiceSelected === slot.note}
                  class:rig={practiceRig.includes(slot.note)}
                  class:correct={practiceFeedback?.pitch === slot.note && !['wrong','missed'].includes(practiceFeedback.result)}
                  class:wrong={practiceFeedback?.pitch === slot.note && ['wrong','missed'].includes(practiceFeedback.result)}
                  class:in-range={inRange(slot.note)}
                  style:--part-color={inRange(slot.note) ? rangeColor : undefined}
                  style:--practice-colour={practiceKeyColour?.(slot.note)}
                  ondragover={e => keyboardDrop(e, slot.note)} ondrop={e => keyboardDrop(e, slot.note)}
                  data-note={slot.note} aria-label={`Note ${slot.note}`}
                  onmousedown={(e) => keyDown(slot.note, e)}
                  onmouseenter={(e) => keyEnter(slot.note, e)}>
            <!-- The other parts, as bands along the top of every key they cover. Click one
                 to make it the part being edited — a six-way split is set without leaving
                 the keyboard. -->
            {#each bandsOn(slot.note) as { part, index } (part.partId)}
              <!-- svelte-ignore a11y_no_static_element_interactions -->
              <span class="band" style={`top:${2 + index * 4}px;background:${partColor(index)}`}
                    ondragover={e => keyboardDrop(e, slot.note, part.partId)} ondrop={e => keyboardDrop(e, slot.note, part.partId)}
                    data-testid={`key-band-${index}`}
                    title={`${partLabel(part)} · ${noteName(part.keyLow)}–${noteName(part.keyHigh)} — click to edit its range`}
                    onmousedown={(e) => { e.stopPropagation(); e.preventDefault(); showPartRange(part.partId); }}></span>
            {/each}
            {#if slot.note % 12 === 0 && slot.note > 0 && (mode === 'range' || whites <= 28)}
              <span class="c-label">{noteName(slot.note)}</span>
            {/if}
          </button>
          {#if slot.sharp >= 0}
            <button type="button" class="piano-key black" class:down={pressed.has(slot.sharp) || $hardwareKeyboardNotes.includes(slot.sharp)}
                    class:contact={practiceContact?.has(slot.sharp)}
                  class:picked={practiceSelected === slot.sharp}
                    class:rig={practiceRig.includes(slot.sharp)}
                  class:correct={practiceFeedback?.pitch === slot.sharp && !['wrong','missed'].includes(practiceFeedback.result)}
                  class:wrong={practiceFeedback?.pitch === slot.sharp && ['wrong','missed'].includes(practiceFeedback.result)}
                  class:in-range={inRange(slot.sharp)}
                    style:--part-color={inRange(slot.sharp) ? rangeColor : undefined}
                  style:--practice-colour={practiceKeyColour?.(slot.sharp)}
                    ondragover={e => keyboardDrop(e, slot.sharp)} ondrop={e => keyboardDrop(e, slot.sharp)}
                  data-note={slot.sharp} aria-label={`Note ${slot.sharp}`}
                    onmousedown={(e) => { e.stopPropagation(); keyDown(slot.sharp, e); }}
                    onmouseenter={(e) => keyEnter(slot.sharp, e)}></button>
          {/if}
        </div>
      {/each}
    </div>
  </div>

</div>

<style>
  /* The guide lies over the top of the keys and takes no room of its own. As a row it pushed
     everything under the keyboard down the moment a drag began, so a sound aimed at one
     collection in the Sounds rail landed on the one above it. */
  .drop-guide-slot { position: relative; height: 0; z-index: 3; pointer-events: none; }
  .drop-guide { position: absolute; top: 0; left: 0; right: 0; padding:.25rem .5rem; color:var(--skin-text, #b2e6ff); background:var(--skin-raised, #223746); }
  .host-keyboard {
    display: flex;
    align-items: stretch;
    gap: 10px;
    margin: 8px 14px;
    padding: 8px 10px;
    border: 1px solid var(--skin-gridS, #3b4652);
    border-radius: 6px;
    background: var(--skin-card, #171a1d);
    user-select: none;
  }
  .host-keyboard.range { border-color: var(--skin-primary, #4a6a7a); }

  /* Fixed geometry is essential here: note names change width while a range moves. Letting
     that text size this column moved the keyboard under the pointer and made the whole row,
     including the octave selector, visibly shake. */
  .side {
    display: flex; flex: 0 0 112px; width: 112px; min-width: 0;
    flex-direction: column; align-items: center; justify-content: center; gap: 4px;
  }
  .play-controls { display: flex; align-items: center; gap: 7px; }
  .octave-controls { display: flex; flex-direction: column; align-items: center; gap: 2px; justify-content: center; }
  .octave-label { color: var(--skin-label, #9aa5b1); font-size: 11px; min-width: 24px; text-align: center; }
  .octave-controls button, .mode-back {
    background: var(--skin-raised, #232a31);
    border: 1px solid var(--skin-gridS, #3b4652);
    border-radius: 4px;
    color: var(--skin-text, #d6dbe0);
    padding: 0 6px 2px;
    cursor: pointer;
    font: inherit;
    line-height: 1.2;
  }
  .octave-controls button { width: 24px; padding: 0 0 2px; }
  .octave-controls button:hover, .mode-back:hover { border-color: var(--skin-primary, #5b9bd5); }
  .octave-controls button:disabled { opacity: 0.38; cursor: default; border-color: var(--skin-gridS, #3b4652); }
  .octave-amount {
    display: flex; flex-direction: column; align-items: center; gap: 4px;
    color: var(--skin-label, #9aa5b1); font-size: 10px;
  }
  .octave-amount select {
    width: 48px;
    background: var(--skin-raised, #232a31);
    border: 1px solid var(--skin-gridS, #3b4652);
    border-radius: 4px;
    color: var(--skin-text, #d6dbe0);
    padding: 1px 3px;
    font: inherit;
  }
  .octave-amount select:hover, .octave-amount select:focus { border-color: var(--skin-primary, #5b9bd5); }
  .range-for {
    box-sizing: border-box; width: 100%; max-width: 110px;
    font-size: 11px; text-align: center; color: var(--skin-text, #d6dbe0);
    border-top: 3px solid var(--part-color, #4a6a7a); padding-top: 3px;
    overflow: hidden; text-overflow: ellipsis; white-space: nowrap;
  }

  .strip { flex: 1; min-width: 0; display: flex; flex-direction: column; }
  .keys { display: flex; align-self: center; height: 74px; min-width: 0; }
  .range .keys { height: 64px; }
  .white-slot { position: relative; flex: 1; min-width: 0; }

  .white {
    position: absolute;
    inset: 0;
    background: var(--skin-keyW, #e8eaec);
    border: 1px solid var(--skin-bg, #10141a);
    border-radius: 0 0 3px 3px;
    cursor: pointer;
    padding: 0;
    overflow: hidden;
  }
  .white.down { background: var(--skin-primary, #9fc4e8); }
  /* The pressed part's keys take its colour — a wash on the whites, a shade on the blacks —
     so where it plays is read off the keyboard itself rather than off a bar beside it. */
  .white.in-range { background: color-mix(in srgb, var(--part-color) 42%, var(--skin-keyW, #e8eaec)); }
  .white.in-range.down { background: color-mix(in srgb, var(--part-color) 70%, var(--skin-keyW, #ffffff)); }
  .c-label {
    position: absolute;
    left: 0; right: 0; bottom: 2px;
    font-size: 9px;
    color: var(--skin-keyB, #4a525a);
    text-align: center;
    white-space: nowrap;
    pointer-events: none;
  }
  .band {
    position: absolute;
    left: 0; right: 0;
    height: 3px;
    cursor: pointer;
    opacity: 0.9;
  }
  .band:hover { height: 5px; opacity: 1; }

  .black {
    position: absolute;
    top: 0;
    right: -30%;
    width: 60%;
    height: 58%;
    background: var(--skin-keyB, #14171a);
    border: 1px solid #000;
    border-radius: 0 0 2px 2px;
    cursor: pointer;
    z-index: 2;
    padding: 0;
  }
  .black.down { background: var(--skin-primary, #3d6fa3); }
  .black.in-range { background: color-mix(in srgb, var(--part-color) 55%, var(--skin-keyB, #14171a)); }
  .black.in-range.down { background: color-mix(in srgb, var(--part-color) 85%, var(--skin-keyW, #ffffff)); }

  /* The rim shares the keys' width exactly — same flex column, same left edge — which is what
     puts a tab over the key it names. */
  .rim { position: relative; height: 14px; margin-bottom: 2px; touch-action: none; }
  .range-strip {
    position: absolute;
    top: 2px; bottom: 0;
    background: color-mix(in srgb, var(--part-color) 75%, var(--skin-keyW, #ffffff));
    border-radius: 3px 3px 0 0;
    cursor: grab;
    min-width: 6px;
  }
  .tab {
    position: absolute;
    top: -2px; bottom: 0;
    width: 10px;
    background: var(--part-color);
    border: 1px solid #ffffffaa;
    border-radius: 3px 3px 0 0;
    cursor: col-resize;
  }
  .tab.low { left: -1px; }
  .tab.high { right: -1px; }
  .tab:hover { background: var(--skin-keyW, #ffffff); }

  .host-keyboard.practice { padding: 0; gap: 0; border: 0; }
  .practice .piano-key:is(.down,.contact,.rig,.correct,.picked) { background:var(--practice-colour); }
  .practice .piano-key.wrong { box-shadow:inset 0 0 0 3px #ed6a65; }
  .practice .piano-key.picked { outline:2px solid var(--host-text);outline-offset:-2px; }
</style>
