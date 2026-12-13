<script>
  import HostConfirmButton from './HostConfirmButton.svelte';
  /**
   * MidiChainPanel.svelte — a part's MIDI inserts, in the order the player put them.
   *
   * What this replaces was welded into the part view: a fixed row of note-shaping fields
   * and exactly one arpeggiator, in an order the code had chosen. Here the chain is a list
   * you compose — add a module, drag it earlier, bypass it, keep two of them — which is why
   * "chorder into arp" and "arp into chorder" are both reachable, and they are genuinely
   * different instruments.
   *
   * Each slot opens its own editor, and the editors are the ones that already existed: the
   * arpeggiator keeps its note and velocity grids, the chorder keeps its learn flow. What
   * changed is who they belong to — a slot, not the part — so a part can carry two
   * arpeggiators drawing two different patterns.
   */
  import PropertyToggle from '../properties/PropertyToggle.svelte';
  import StrumEditor from './midiModules/StrumEditor.svelte';
  import HumanizeEditor from './midiModules/HumanizeEditor.svelte';
  import ChordsEditor from './midiModules/ChordsEditor.svelte';
  import ArpEditor from './midiModules/ArpEditor.svelte';
  import ResponseEditor from './midiModules/ResponseEditor.svelte';
  import EchoEditor from './midiModules/EchoEditor.svelte';
  import KeyEditor from './midiModules/KeyEditor.svelte';
  import ModuleBar from './midiModules/ModuleBar.svelte';
  import SmallModuleEditors from './midiModules/SmallModuleEditors.svelte';
  import { RATE_CHOICES } from '../utils/arpLane.js';
  import { shapeLabel } from '../utils/chordBuilder.js';
  import { HUMANIZE_FEELS, humanizeFeelOf, beatsToMs } from '../utils/noteModuleViews.js';
  import {
    showSurfaceStagePage, hostState, hostArpStep, hostChordLearn,
    midiSlotTypes, midiSlotLabels,
    previewMidiModule, addMidiSlot, splitLegacyShaping, removeMidiSlot, moveMidiSlot, setMidiSlotBypassed, setMidiSlotOptions,
    reorderIndexForDrop,
    hostCanvasDrag, selectArticulation,
    learnKeyChord, cancelKeyChordLearn, clearKeyChord, hostChordsLive, chordPad, chordStep,
    hostMidiActivity, saveResponseProfile, removeResponseProfile, setPartKey,
    hostModuleActivity, saveModulePreset, removeModulePreset,
  } from '../stores/instrumentHost.js';

  let { part, openSlotId = $bindable('') } = $props();

  let drumKey=$state(36);
  let moduleMenu = $state(false);
  let auditionType = '';
  function audition(partId,type) {
    if (auditionType === type) return;
    auditionType = type;
    previewMidiModule(partId,type);
  }
  $effect(() => {
    const id = part.partId;
    const open = moduleMenu;
    return () => { if (open) audition(id,''); };
  });
  let chain = $derived(part?.midiChain ?? []);
  // The scale names the build understands come from the native side, like everywhere else.
  let scales = $derived($hostState.performance.scales);
  // The pictures label time in milliseconds at the tempo actually set.
  let tempo = $derived($hostState.performance.transport?.tempo ?? 120);
  let openSlot = $derived(chain.find((slot) => slot.slotId === openSlotId) ?? null);

  const NOTE_NAMES = ['C', 'C#', 'D', 'D#', 'E', 'F', 'F#', 'G', 'G#', 'A', 'A#', 'B'];
  const STRUM_LABELS = {
    ascending: 'low → high', descending: 'high → low', alternate: 'alternate',
    'outside in': 'outside → in', 'inside out': 'inside → out', random: 'harp scatter',
  };
  const MPE_FORMAT_LABELS = {
    mpe: 'MPE', 'poly aftertouch': 'Poly AT', 'channel pressure': 'Channel AT', cc: 'CC',
  };
  const keyName = (n) => `${NOTE_NAMES[((n % 12) + 12) % 12]}${Math.floor(n / 12) - 1}`;

  const set = (slot, fields) => setMidiSlotOptions(part.partId, slot.slotId, fields);

  // The modules' lights: a count from the host that moves whenever a module changes a note. A
  // move lights the module for a moment, so you can see which one is doing something.
  let busy = $state(new Set());
  let seenCounts = {};
  $effect(() => {
    const counts = $hostModuleActivity[part?.partId] ?? {};
    const moved = Object.keys(counts).filter((id) => seenCounts[id] !== undefined && counts[id] !== seenCounts[id]);
    seenCounts = { ...counts };
    if (!moved.length) return;
    busy = new Set([...busy, ...moved]);
    setTimeout(() => { busy = new Set([...busy].filter((id) => !moved.includes(id))); }, 140);
  });
  /** The key a module plays in: the part's song key when it follows it, else its own. */
  const songKeyOf = (slot) => (slot.fx.followSongKey
    ? { root: part.keyRoot, scale: part.keyScale } : { root: slot.fx.scaleRoot, scale: slot.fx.scaleType });

  /** What a slot is doing, in a few words, so a collapsed chain still reads. */
  function summary(slot) {
    if (['arp', 'sequencer'].includes(slot.type))
      return slot.arp.enabled
        ? [slot.arp.mode === 'pattern' ? 'drawn' : slot.arp.mode,
           `${RATE_CHOICES.find(([n]) => n === slot.arp.stepsPerBeat)?.[1] ?? `${slot.arp.stepsPerBeat}/beat`}`
             + (slot.arp.feel === 'triplet' ? 'T' : slot.arp.feel === 'dotted' ? '.' : ''),
           `${slot.arp.octaves} oct`,
           ...(slot.arp.ratchetPattern.some((n) => n > 1) ? ['repeats'] : []),
           ...(slot.arp.latch ? ['latched'] : [])].join(' · ')
        : 'off';
    if (slot.type === 'key') {
      const key = songKeyOf(slot);
      const parts = [`${NOTE_NAMES[key.root]} ${key.scale}${slot.fx.followSongKey ? '' : ' (own)'}`];
      if (slot.fx.transpose) parts.push(`${slot.fx.transpose > 0 ? '+' : ''}${slot.fx.transpose} ${slot.fx.transposeMode === 'diatonic' ? 'steps' : 'st'}`);
      parts.push(!slot.fx.constrainToScale ? 'all notes' : slot.fx.scaleFold === 'drop' ? 'drops others' : 'snaps');
      return parts.join(' · ');
    }
    if (slot.type === 'chord') {
      const follows = slot.fx.chordFollow && slot.fx.chord !== 'off';
      const maps = slot.fx.chordKeyMap && slot.fx.keyMap.length > 0;
      const pads = slot.fx.chordPads && slot.fx.padMap.some((p) => p >= 0);
      const steps = slot.fx.chordProgression && slot.fx.progression.length > 0;
      if (!follows && !maps && !pads && !steps) return 'off';
      const details = [];
      if (follows) {
        details.push(`follow ${shapeLabel(slot.fx.chord)}`);
        if (slot.fx.chordInversion > 0) details.push(`inv ${slot.fx.chordInversion}`);
        if (slot.fx.chordVoicing !== 'close') details.push(slot.fx.chordVoicing);
        if (slot.fx.chordVoiceLeading) details.push('voice lead');
      }
      if (maps) details.push(`${slot.fx.keyMap.length} mapped ${slot.fx.keyMap.length === 1 ? 'key' : 'keys'}`);
      if (pads) details.push(`${slot.fx.padMap.filter((p) => p >= 0).length} pads`);
      if (steps) details.push(`${slot.fx.progression.length}-step progression`);
      return details.join(' · ');
    }
    if (slot.type === 'velocity') {
      if (slot.fx.velocityFixed > 0) return `fixed ${slot.fx.velocityFixed}`;
      const shaped = slot.fx.velocityCurve !== 'linear'
        || slot.fx.velocityInputMin !== 1 || slot.fx.velocityInputMax !== 127
        || slot.fx.velocityOutputMin !== 1 || slot.fx.velocityOutputMax !== 127;
      const velocity = shaped ? slot.fx.velocityCurve : `× ${slot.fx.velocityScale}`;
      return slot.fx.expressionEnabled ? `${velocity} · + expression` : velocity;
    }
    // The later note modules. Each says "off" in the state that changes nothing, because a
    // module that is doing nothing should say so rather than look configured.
    if (slot.type === 'echo')
      return slot.mod.echoRepeats === 0 ? 'off'
        : `${slot.mod.echoRepeats}× · ${beatLabel(slot.mod.echoStepBeats)}`
          + (slot.mod.echoFeel === 'dotted' ? ' dotted' : slot.mod.echoFeel === 'triplet' ? ' triplet' : '')
          + (slot.mod.echoTranspose ? ` · ${slot.mod.echoTranspose > 0 ? '+' : ''}${slot.mod.echoTranspose}`
             + (slot.mod.echoScaleClimb ? ' steps' : 'st') : '');
    if (slot.type === 'strum')
      return slot.mod.strumBeats === 0 ? 'off'
        : `${beatLabel(slot.mod.strumBeats)} · ${STRUM_LABELS[slot.mod.strumPattern] ?? slot.mod.strumPattern}`;
    if (slot.type === 'humanize')
      return slot.mod.humanizeTimingBeats === 0 && slot.mod.humanizeVelocity === 0
          && slot.mod.humanizeGatePercent === 0 ? 'off'
        : (HUMANIZE_FEELS.find((f) => f.id === humanizeFeelOf({ timing: slot.mod.humanizeTimingBeats,
              velocity: slot.mod.humanizeVelocity, gate: slot.mod.humanizeGatePercent }))?.label
            ?? `${beatsToMs(slot.mod.humanizeTimingBeats, tempo)} ms · ±${slot.mod.humanizeVelocity} vel`)
          + (slot.mod.humanizeGatePercent ? ` · ±${slot.mod.humanizeGatePercent}% gate` : '')
          + (slot.mod.humanizePreserveChords ? ' · chord lock' : '')
          + (slot.mod.humanizeProtectBeats ? ' · beat anchors' : '');
    if (slot.type === 'chance')
      return (slot.mod.chance >= 1 ? 'every note' : `${Math.round(slot.mod.chance * 100)}%`)
        + (slot.mod.chance < 1 && slot.mod.chanceKeepDownbeats ? ' · beats kept' : '')
        + (slot.mod.chance < 1 && slot.mod.chanceSoftFirst ? ' · soft first' : '');
    if (slot.type === 'length')
      return slot.mod.legato ? 'legato'
        : slot.mod.lengthBeats === 0 ? 'as played'
        : `${slot.mod.lengthMode === 'fixed' ? '' : `${slot.mod.lengthMode} `}${beatLabel(slot.mod.lengthBeats)}`;
    if (slot.type === 'latch')
      return slot.mod.latchOn
        ? `holding · ${slot.mod.latchMode === 'add' ? 'adds' : slot.mod.latchMode === 'toggle' ? 'toggles' : 'replaces'}`
          + (slot.mod.latchPedalRelease ? ' · pedal lets go' : '')
        : 'off';
    if (slot.type === 'mpe')
      return slot.mod.mpeEnabled
        ? `${MPE_FORMAT_LABELS[slot.mod.mpeInput]} → ${MPE_FORMAT_LABELS[slot.mod.mpeOutput]}`
        : 'off';
    if (slot.type === 'articulation')
      return slot.mod.articulationEnabled
        ? `${slot.mod.articulations.length} mapped`
        : 'off';
    return 'transpose · scale · chord · velocity';
  }

  function addArticulation(slot) {
    if (slot.mod.articulations.length >= 32) return;
    const triggerNote = Math.min(127, 24 + slot.mod.articulations.length);
    const articulationId = globalThis.crypto?.randomUUID?.()
      ?? `articulation-${Date.now()}-${slot.mod.articulations.length}`;
    set(slot, {
      articulationEnabled: true,
      articulations: [...slot.mod.articulations, {
        articulationId, name: `Articulation ${slot.mod.articulations.length + 1}`,
        triggerNote, triggerChannel: 0, type: 'keyswitch', outputChannel: 0,
        keyswitchNote: triggerNote, keyswitchVelocity: 100,
        program: 0, bankMsb: -1, bankLsb: -1, controller: 0, controllerValue: 127,
      }],
    });
  }

  function updateArticulation(slot, articulationId, fields) {
    set(slot, { articulations: slot.mod.articulations.map((entry) =>
      entry.articulationId === articulationId ? { ...entry, ...fields } : entry) });
  }

  function removeArticulation(slot, articulationId) {
    set(slot, { articulations: slot.mod.articulations.filter((entry) =>
      entry.articulationId !== articulationId) });
  }

  /** Beats as a musician reads them. Everything in these modules is timed in beats rather
      than milliseconds — a strum that is right at 90bpm is wrong at 160 — so the labels have
      to be musical too, or the numbers mean nothing on the way in. */
  const BEAT_CHOICES = [
    [0.0625, '1/64'], [0.125, '1/32'], [0.25, '1/16'], [0.375, '1/16.'],
    [0.5, '1/8'], [0.75, '1/8.'], [1, '1/4'], [1.5, '1/4.'], [2, '1/2'], [4, 'bar'],
  ];
  const beatLabel = (beats) =>
    BEAT_CHOICES.find(([value]) => Math.abs(value - beats) < 1e-6)?.[1]
      ?? `${Number(beats).toFixed(3).replace(/0+$/, '').replace(/\.$/, '')} beats`;

  // --- dragging a module to reorder the chain ----------------------------------------------
  //
  // The arrows still work and are still the keyboard's way to do this; the grip is the one
  // that reads as an order you can rearrange. Same shape as the insert chain in
  // InstrumentHostView, same shared arithmetic — reorderIndexForDrop owns the off-by-one when
  // a row travels downwards, which is the only part of this that can be quietly wrong.
  let slotDrag = $state({ id: '', overId: '', after: false });

  function slotDragStart(event, slotId) {
    const slot = chain.find(block => block.slotId === slotId);
    hostCanvasDrag.set({kind:'module',id:slotId,source:part.partId,label:midiSlotLabels[slot.type]});
    slotDrag = { id: slotId, overId: '', after: false };
    event.dataTransfer?.setData('text/plain', slotId);
    if (event.dataTransfer) event.dataTransfer.effectAllowed = 'copyMove';
  }

  function slotDragEnd() { hostCanvasDrag.set({kind:'',id:'',label:''}); slotDrag = { id: '', overId: '', after: false }; }

  const inLowerHalf = (event) => {
    const box = event.currentTarget.getBoundingClientRect();
    return event.clientY > box.top + box.height / 2;
  };

  function slotDragOver(event, overId) {
    if (!slotDrag.id) return;
    event.preventDefault();
    // Must match the source's effectAllowed, or the browser cancels the drop silently.
    if (event.dataTransfer) event.dataTransfer.dropEffect = 'move';
    slotDrag = { ...slotDrag, overId, after: inLowerHalf(event) };
  }

  function slotDrop(event, overId) {
    if (!slotDrag.id) return;
    event.preventDefault();
    const index = reorderIndexForDrop(chain.findIndex((s) => s.slotId === slotDrag.id),
                                      chain.findIndex((s) => s.slotId === overId),
                                      inLowerHalf(event));
    if (index >= 0) moveMidiSlot(part.partId, slotDrag.id, index);
    slotDragEnd();
  }

</script>

<div class="midi-chain" data-testid="host-midi-chain">
  <div class="fx-head">
    <strong>MIDI chain</strong>
    <div class="module-picker" role="group" aria-label="Add a MIDI module"
         onfocusout={e=>{if(!e.currentTarget.contains(e.relatedTarget)) moduleMenu=false;}}
         >
      <button type="button" aria-expanded={moduleMenu} onclick={()=>moduleMenu=!moduleMenu}>+ Add module…</button>
      {#if moduleMenu}
        <div class="module-list" role="group" aria-label="Audition modules" onpointerleave={()=>audition(part.partId,'')}>
          {#each midiSlotTypes.filter(type => type !== 'fx') as type (type)}
            <button type="button" data-module-type={type} onkeydown={e=>{if(e.key==='Escape') moduleMenu=false;}} onfocus={()=>audition(part.partId,type)} onpointerenter={()=>audition(part.partId,type)}
                    onclick={()=>{addMidiSlot(part.partId,type,true); audition(part.partId,''); moduleMenu=false;}}>{midiSlotLabels[type]}</button>
          {/each}
        </div>
      {/if}
    </div>
  </div>

  {#if chain.length === 0}
    <div class="empty-hint">No MIDI modules — notes reach the instrument untouched.</div>
  {/if}

  {#each chain as slot, index (slot.slotId)}
    <div class="slot" class:bypassed={slot.bypassed} class:open={openSlotId === slot.slotId}
         class:drop-before={slotDrag.overId === slot.slotId && !slotDrag.after}
         class:drop-after={slotDrag.overId === slot.slotId && slotDrag.after}
         class:lifted={slotDrag.id === slot.slotId}
         data-testid="midi-slot"
         role="presentation"
         ondragover={(e) => slotDragOver(e, slot.slotId)}
         ondrop={(e) => slotDrop(e, slot.slotId)}>
      <div class="slot-head">
        <span class="slot-grip" draggable="true" title="Drag to reorder" aria-hidden="true"
              ondragstart={(e) => slotDragStart(e, slot.slotId)}
              ondragend={slotDragEnd}>⠿</span>
        <span class="slot-index">{index + 1}</span>
        <span class="slot-light" class:on={!slot.bypassed} class:busy={busy.has(slot.slotId)}
              data-testid="slot-light" title={slot.bypassed ? 'Bypassed' : 'On — flickers when it changes a note'} aria-hidden="true"></span>
        <button type="button" class="ghost slot-name"
                onclick={() => (openSlotId = openSlotId === slot.slotId ? '' : slot.slotId)}>
          {midiSlotLabels[slot.type]}
          <span class="slot-summary">{summary(slot)}</span>
        </button>
        {#if slot.type !== 'fx'}
          <button type="button" class="ghost" title="Edit this module on the CTRL49"
                  onclick={() => showSurfaceStagePage('chain',{partId:part.partId,slotId:slot.slotId})}>CTRL49</button>
        {/if}
        <button type="button" class="ghost" title="Earlier in the chain" disabled={index === 0}
                onclick={() => moveMidiSlot(part.partId, slot.slotId, index - 1)}>▲</button>
        <button type="button" class="ghost" title="Later in the chain" disabled={index === chain.length - 1}
                onclick={() => moveMidiSlot(part.partId, slot.slotId, index + 1)}>▼</button>
        <PropertyToggle compact label="Byp" value={slot.bypassed} ariaLabel={`Bypass ${midiSlotLabels[slot.type]}`}
                        onchange={(on) => setMidiSlotBypassed(part.partId, slot.slotId, on)} />
        <HostConfirmButton identity={JSON.stringify([part.partId, slot.slotId])} type="button" class="ghost danger" title="Remove this module"
                onclick={() => removeMidiSlot(part.partId, slot.slotId)}>×</HostConfirmButton>
      </div>

      {#if openSlotId === slot.slotId}
        <div class="slot-body">
          {#if slot.type === 'fx'}
            {@const needed = slot.fx.drumNotes?.length ? 3 : 2}
            <button type="button" disabled={chain.length + needed > 8 || $hostState.stageLocked}
                    onclick={() => splitLegacyShaping(part.partId, slot.slotId)}>Split Note shaping into modules</button>
            <span class="hint">{chain.length + needed > 8 ? `This split needs ${needed} free MIDI slots.` :
              'Velocity, Key and Chords become separately editable. Chord trigger ranges then follow the output of Key.'}</span>
          {/if}
          {#if slot.type !== 'articulation'}
            <ModuleBar {slot} partId={part.partId} presets={$hostState.modulePresets.filter((p) => p.type === slot.type)}
                       set={(fields) => set(slot, fields)}
                       onsave={(name, settings) => saveModulePreset(slot.type, name, settings)}
                       onremove={(name) => removeModulePreset(slot.type, name)} />
          {/if}
          {#if slot.type==='drumMap'}
            <label>Incoming note <input type="number" min="0" max="127" bind:value={drumKey} /></label>
            <label>Play note <input type="number" min="0" max="127" value={slot.fx.drumNotes?.[drumKey] ?? drumKey}
              onchange={e=>{
                const src=Math.max(0,Math.min(127,Math.round(drumKey || 0)));
                const notes=Array.from({length:Math.max(src+1,slot.fx.drumNotes?.length ?? 0)},(_,i)=>slot.fx.drumNotes?.[i] ?? i);
                notes[src]=Number(e.currentTarget.value);set(slot,{drumNotes:notes});
              }} /></label>
          {/if}
          {#if slot.type === 'key' || slot.type === 'fx'}
            <KeyEditor fx={slot.fx} set={(fields) => set(slot, fields)} {part} {scales} {chain} labels={midiSlotLabels}
                       onsetkey={(fields) => setPartKey(part.partId, fields)} onsetslot={(s, fields) => set(s, fields)} />
          {/if}

          {#if slot.type === 'chord' || slot.type === 'fx'}
            <ChordsEditor fx={slot.fx} songKey={songKeyOf(slot)} set={(fields) => set(slot, fields)} partId={part.partId} slotId={slot.slotId}
                          {scales} learn={$hostChordLearn}
                          onlearn={() => learnKeyChord(part.partId, slot.slotId)}
                          oncancel={() => cancelKeyChordLearn()}
                          onclear={(key) => clearKeyChord(part.partId, key, slot.slotId)}
                          live={$hostChordsLive[part.partId]}
                          onpad={(pad, velocity) => chordPad(part.partId, slot.slotId, pad, velocity)}
                          onstep={(move) => chordStep(part.partId, slot.slotId, move)} />
          {/if}

          {#if slot.type === 'velocity' || slot.type === 'fx'}
            <ResponseEditor fx={slot.fx} set={(fields) => set(slot, fields)} identity={slot.slotId}
                            profiles={$hostState.responseProfiles} portProfile={$hostState.responseProfileForPorts}
                            activity={$hostMidiActivity}
                            onsaveprofile={(name, portHint, fx) => saveResponseProfile(name, portHint, fx)}
                            onremoveprofile={(name) => removeResponseProfile(name)} />
          {/if}

          {#if slot.type === 'echo'}
            <EchoEditor mod={slot.mod} set={(fields) => set(slot, fields)} tempo={tempo} beatChoices={BEAT_CHOICES}
                        scale={{ type: songKeyOf(slot).scale, root: songKeyOf(slot).root }} />
          {/if}

          {#if slot.type === 'strum'}
            <StrumEditor mod={slot.mod} set={(fields) => set(slot, fields)} tempo={tempo} beatChoices={BEAT_CHOICES} />
          {/if}

          {#if slot.type === 'humanize'}
            <HumanizeEditor mod={slot.mod} set={(fields) => set(slot, fields)} tempo={tempo} />
          {/if}

          {#if slot.type === 'chance' || slot.type === 'length' || slot.type === 'latch'}
            <SmallModuleEditors kind={slot.type} mod={slot.mod} set={(fields) => set(slot, fields)} beatChoices={BEAT_CHOICES} />
          {/if}

          {#if slot.type === 'mpe'}
            <div class="mpe-controls" data-testid="mpe-transformer-controls">
              <PropertyToggle compact label={slot.mod.mpeEnabled ? 'On' : 'Off'}
                              value={slot.mod.mpeEnabled} ariaLabel="MPE transformer"
                              onchange={(on) => set(slot, { mpeEnabled: on })} />
              <label class="mini-field">Input
                <select value={slot.mod.mpeInput}
                        onchange={(e) => set(slot, { mpeInput: e.currentTarget.value })}>
                  <option value="mpe">MPE member channels</option>
                  <option value="poly aftertouch">Poly aftertouch</option>
                  <option value="channel pressure">Channel aftertouch</option>
                  <option value="cc">MIDI CC</option>
                </select>
              </label>
              {#if slot.mod.mpeInput === 'mpe'}
                <label class="mini-field">MPE input axis
                  <select value={slot.mod.mpeInputAxis}
                          onchange={(e) => set(slot, { mpeInputAxis: e.currentTarget.value })}>
                    <option value="pressure">Pressure · Channel AT</option>
                    <option value="timbre">Timbre · CC74</option>
                    <option value="pitch bend">Pitch · bend</option>
                  </select>
                </label>
              {:else if slot.mod.mpeInput === 'cc'}
                <label class="mini-field">Input CC
                  <input type="number" min="0" max="127" value={slot.mod.mpeInputCc}
                         onchange={(e) => set(slot, { mpeInputCc: Number(e.currentTarget.value) })} />
                </label>
              {/if}
              <span class="mpe-arrow" aria-hidden="true">→</span>
              <label class="mini-field">Output
                <select value={slot.mod.mpeOutput}
                        onchange={(e) => set(slot, { mpeOutput: e.currentTarget.value })}>
                  <option value="mpe">MPE member channels</option>
                  <option value="poly aftertouch">Poly aftertouch</option>
                  <option value="channel pressure">Channel aftertouch</option>
                  <option value="cc">MIDI CC</option>
                </select>
              </label>
              {#if slot.mod.mpeOutput === 'mpe'}
                <label class="mini-field">MPE output axis
                  <select value={slot.mod.mpeOutputAxis}
                          onchange={(e) => set(slot, { mpeOutputAxis: e.currentTarget.value })}>
                    <option value="pressure">Pressure · Channel AT</option>
                    <option value="timbre">Timbre · CC74</option>
                    <option value="pitch bend">Pitch · bend</option>
                  </select>
                </label>
              {:else if slot.mod.mpeOutput === 'cc'}
                <label class="mini-field">Output CC
                  <input type="number" min="0" max="127" value={slot.mod.mpeOutputCc}
                         onchange={(e) => set(slot, { mpeOutputCc: Number(e.currentTarget.value) })} />
                </label>
              {/if}
            </div>
            <div class="mpe-routing">
              {#if slot.mod.mpeInput === 'mpe' || slot.mod.mpeOutput === 'mpe'}
                <label class="mini-field">First member
                  <input type="number" min="1" max="16" value={slot.mod.mpeMemberFirst}
                         onchange={(e) => set(slot, { mpeMemberFirst: Number(e.currentTarget.value) })} />
                </label>
                <label class="mini-field">Last member
                  <input type="number" min="1" max="16" value={slot.mod.mpeMemberLast}
                         onchange={(e) => set(slot, { mpeMemberLast: Number(e.currentTarget.value) })} />
                </label>
              {/if}
              {#if slot.mod.mpeOutput === 'channel pressure' || slot.mod.mpeOutput === 'cc'
                    || (slot.mod.mpeInput === 'mpe' && slot.mod.mpeOutput === 'poly aftertouch')}
                <label class="mini-field">Output channel
                  <input type="number" min="1" max="16" value={slot.mod.mpeOutputChannel}
                         onchange={(e) => set(slot, { mpeOutputChannel: Number(e.currentTarget.value) })} />
                </label>
              {/if}
              {#if (slot.mod.mpeInput === 'mpe' || slot.mod.mpeInput === 'poly aftertouch')
                    && (slot.mod.mpeOutput === 'channel pressure' || slot.mod.mpeOutput === 'cc')}
                <label class="mini-field">Poly → mono
                  <select value={slot.mod.mpeCollapse}
                          onchange={(e) => set(slot, { mpeCollapse: e.currentTarget.value })}>
                    <option value="latest">Latest gesture</option>
                    <option value="highest">Highest gesture</option>
                    <option value="average">Average voices</option>
                  </select>
                </label>
              {/if}
              <span class="hint mpe-hint">MPE uses one member channel per note: bend for pitch, CC74 for timbre, and channel aftertouch for pressure. Converting to one channel is necessarily lossy.</span>
            </div>
          {/if}

          {#if slot.type === 'articulation'}
            <div class="articulation-editor">
              <div class="articulation-toolbar">
                <PropertyToggle compact
                                label={slot.mod.articulationEnabled ? 'On' : 'Off'}
                                value={slot.mod.articulationEnabled}
                                ariaLabel="Articulation manager"
                                onchange={(on) => set(slot, { articulationEnabled: on })} />
                <label class="mini-field map-name">Map name
                  <input type="text" maxlength="80" value={slot.mod.articulationMapName}
                         placeholder="e.g. BBCSO Core"
                         onchange={(e) => set(slot, { articulationMapName: e.currentTarget.value })} />
                </label>
                <button type="button" class="ghost" disabled={slot.mod.articulations.length >= 32}
                        onclick={() => addArticulation(slot)}>+ Articulation</button>
                <span class="hint articulation-hint">Trigger notes are control keys: they work outside this part's playable key zone. Generated keyswitch, program and CC messages bypass transpose, scale and chorder modules.</span>
              </div>

              {#if slot.mod.articulations.length === 0}
                <div class="empty-hint">No articulations mapped. Add one, choose its trigger key, then choose what the instrument expects.</div>
              {/if}

              <div class="articulation-list">
                {#each slot.mod.articulations as articulation, articulationIndex (articulation.articulationId)}
                  <div class="articulation-row">
                    <button type="button" class="articulation-trigger"
                            title={`Send ${keyName(articulation.triggerNote)} now`}
                            disabled={!slot.mod.articulationEnabled || slot.bypassed || !part.enabled}
                            onclick={() => selectArticulation(part.partId, slot.slotId, articulation.articulationId)}>
                      <span>{keyName(articulation.triggerNote)}</span>
                      <small>play</small>
                    </button>
                    <label class="mini-field articulation-name">Name
                      <input type="text" maxlength="80" value={articulation.name}
                             onchange={(e) => updateArticulation(slot, articulation.articulationId,
                                                                  { name: e.currentTarget.value })} />
                    </label>
                    <label class="mini-field">Trigger note
                      <input type="number" min="0" max="127" value={articulation.triggerNote}
                             title={keyName(articulation.triggerNote)}
                             onchange={(e) => updateArticulation(slot, articulation.articulationId,
                                                                  { triggerNote: Number(e.currentTarget.value) })} />
                    </label>
                    <label class="mini-field">Trigger channel
                      <select value={articulation.triggerChannel}
                              onchange={(e) => updateArticulation(slot, articulation.articulationId,
                                                                   { triggerChannel: Number(e.currentTarget.value) })}>
                        <option value={0}>part input</option>
                        {#each Array.from({ length: 16 }, (_, i) => i + 1) as channel (channel)}
                          <option value={channel}>{channel}</option>
                        {/each}
                      </select>
                    </label>
                    <label class="mini-field">Sends
                      <select value={articulation.type}
                              onchange={(e) => updateArticulation(slot, articulation.articulationId,
                                                                   { type: e.currentTarget.value })}>
                        <option value="keyswitch">Keyswitch</option>
                        <option value="program change">Bank + program</option>
                        <option value="cc">MIDI CC</option>
                      </select>
                    </label>
                    <label class="mini-field">Output channel
                      <select value={articulation.outputChannel}
                              onchange={(e) => updateArticulation(slot, articulation.articulationId,
                                                                   { outputChannel: Number(e.currentTarget.value) })}>
                        <option value={0}>same</option>
                        {#each Array.from({ length: 16 }, (_, i) => i + 1) as channel (channel)}
                          <option value={channel}>{channel}</option>
                        {/each}
                      </select>
                    </label>

                    {#if articulation.type === 'keyswitch'}
                      <label class="mini-field">Keyswitch note
                        <input type="number" min="0" max="127" value={articulation.keyswitchNote}
                               title={keyName(articulation.keyswitchNote)}
                               onchange={(e) => updateArticulation(slot, articulation.articulationId,
                                                                    { keyswitchNote: Number(e.currentTarget.value) })} />
                      </label>
                      <label class="mini-field">Velocity
                        <input type="number" min="1" max="127" value={articulation.keyswitchVelocity}
                               onchange={(e) => updateArticulation(slot, articulation.articulationId,
                                                                    { keyswitchVelocity: Number(e.currentTarget.value) })} />
                      </label>
                    {:else if articulation.type === 'program change'}
                      <label class="mini-field">Bank MSB
                        <input type="number" min="-1" max="127" value={articulation.bankMsb}
                               title="-1 sends no Bank MSB"
                               onchange={(e) => updateArticulation(slot, articulation.articulationId,
                                                                    { bankMsb: Number(e.currentTarget.value) })} />
                      </label>
                      <label class="mini-field">Bank LSB
                        <input type="number" min="-1" max="127" value={articulation.bankLsb}
                               title="-1 sends no Bank LSB"
                               onchange={(e) => updateArticulation(slot, articulation.articulationId,
                                                                    { bankLsb: Number(e.currentTarget.value) })} />
                      </label>
                      <label class="mini-field">Program · 1–128
                        <input type="number" min="1" max="128" value={articulation.program + 1}
                               onchange={(e) => updateArticulation(slot, articulation.articulationId,
                                                                    { program: Number(e.currentTarget.value) - 1 })} />
                      </label>
                    {:else}
                      <label class="mini-field">CC
                        <input type="number" min="0" max="127" value={articulation.controller}
                               onchange={(e) => updateArticulation(slot, articulation.articulationId,
                                                                    { controller: Number(e.currentTarget.value) })} />
                      </label>
                      <label class="mini-field">Value
                        <input type="number" min="0" max="127" value={articulation.controllerValue}
                               onchange={(e) => updateArticulation(slot, articulation.articulationId,
                                                                    { controllerValue: Number(e.currentTarget.value) })} />
                      </label>
                    {/if}

                    <HostConfirmButton identity={JSON.stringify([slot.slotId, articulation.articulationId])} type="button" class="ghost danger articulation-remove"
                            title={`Remove ${articulation.name || `articulation ${articulationIndex + 1}`}`}
                            onclick={() => removeArticulation(slot, articulation.articulationId)}>×</HostConfirmButton>
                  </div>
                {/each}
              </div>
            </div>
          {/if}

          {#if ['arp', 'sequencer'].includes(slot.type)}
            <ArpEditor sequencer={slot.type === 'sequencer'} arp={slot.arp} set={(fields) => set(slot, fields)} identity={slot.slotId}
                       playStep={$hostArpStep[part.partId] ?? -1} />
          {/if}
        </div>
      {/if}
    </div>
  {/each}
</div>

<style>
  .module-picker { position:relative; }
  .module-list { position:absolute; right:0; z-index:5; display:grid; min-width:10em; max-height:16em; overflow:auto; background:var(--panel, #1b2127); }
  .module-list button { text-align:left; }
  .midi-chain { display: flex; flex-direction: column; gap: 6px; border-top: 1px solid var(--host-line-soft);
                padding-top: 8px; }
  .fx-head { display: flex; align-items: center; justify-content: space-between; gap: 8px; }
  .slot { border: 1px solid var(--host-line-soft); border-radius: var(--host-radius-panel); background: var(--host-surface-raised); }
  .slot.open { border-color: var(--host-accent); }
  /* The insertion line, drawn on the side the module will land. An inset shadow rather than a
     real element, so nothing shifts under the pointer while you are aiming at it. */
  .slot.drop-before { box-shadow: inset 0 2px 0 0 var(--skin-primary, #5b9bd5); }
  .slot.drop-after  { box-shadow: inset 0 -2px 0 0 var(--skin-primary, #5b9bd5); }
  .slot.lifted { opacity: 0.45; }
  .slot-grip { flex: none; cursor: grab; color: var(--skin-foot, #66707b); font-size: 13px; line-height: 1; user-select: none; }
  .slot-grip:hover { color: var(--skin-text, #d6dbe0); }
  .slot-head { display: flex; align-items: center; gap: 6px; padding: 5px 6px; }
  .slot-light { width: 8px; height: 8px; border-radius: 50%; flex: none; background: var(--host-text-faint, #65717c); }
  .slot-light.on { background: var(--host-active, #58a879); box-shadow: 0 0 5px var(--host-active, #58a879); }
  .slot-light.on.busy { background: var(--skin-on, #b5ffd2); box-shadow: 0 0 9px var(--skin-on, #8cf5b5); }
  .slot-index { color: var(--skin-foot, #66707b); font-size: 10px; width: 12px; }
  /* Green runs, red is bypassed — the same language as the insert rows.
     The selector carries .slot-head for weight, not for reach: this name is also a .ghost
     button, and .ghost sets a colour of its own at equal specificity further down, so a plain
     .slot-name rule loses to it on source order. That is the third colour in this file to be
     eaten by .ghost; a semantic colour on a utility-classed element has to out-specify it. */
  .slot-name { flex: 1; text-align: left; display: flex; align-items: baseline; gap: 8px;
               font-size: 12px; }
  .slot-head .slot-name { color: var(--skin-on, #8fc4a8); }
  .slot.bypassed .slot-name { color: #d68a8a; }
  .slot-summary { color: var(--skin-dim, #7d8894); font-size: 10px; }
  .slot-body { display: flex; flex-wrap: wrap; gap: 8px; padding: 0 8px 8px; }
  .mini-field { display: flex; flex-direction: column; gap: 3px; color: var(--skin-label, #9aa5b1); font-size: 11px; }
  .mpe-controls, .mpe-routing { display: flex; flex-wrap: wrap; align-items: flex-end; gap: 8px; width: 100%; }
  .mpe-routing { padding-top: 7px; border-top: 1px solid var(--host-line-soft); }
  .mpe-controls select { min-width: 142px; }
  .mpe-controls input, .mpe-routing input { width: 54px; }
  .mpe-arrow { align-self: center; color: var(--host-accent); font-size: 18px; }
  .mpe-hint { max-width: 360px; line-height: 1.4; }
  .articulation-editor { width: 100%; display: flex; flex-direction: column; gap: 8px; }
  .articulation-toolbar { display: flex; flex-wrap: wrap; align-items: flex-end; gap: 8px; }
  .articulation-toolbar .map-name { flex: 0 1 240px; }
  .articulation-toolbar .map-name input { width: 220px; }
  .articulation-hint { max-width: 620px; line-height: 1.4; }
  .articulation-list { display: flex; flex-direction: column; gap: 5px; width: 100%; }
  .articulation-row { display: flex; flex-wrap: wrap; align-items: flex-end; gap: 6px;
                      padding: 7px; border: 1px solid var(--host-line-soft);
                      border-radius: var(--host-radius-panel); background: var(--skin-bg, #111820); }
  .articulation-row input[type="number"] { width: 64px; }
  .articulation-row select { min-width: 94px; }
  .articulation-name { flex: 1 1 150px; }
  .articulation-name input { width: 100%; min-width: 130px; }
  .articulation-trigger { width: 48px; height: 39px; display: flex; flex-direction: column;
                          justify-content: center; align-items: center; border: 1px solid var(--host-accent);
                          border-radius: var(--host-radius-control); background: var(--host-accent-surface);
                          color: var(--host-text); cursor: pointer; }
  .articulation-trigger span { font: 600 11px var(--host-font-mono, monospace); }
  .articulation-trigger small { color: var(--host-text-dim); font-size: 8px; text-transform: uppercase; }
  .slot :global(.articulation-remove) { align-self: center; margin-left: auto; }
  .hint { color: var(--skin-foot, #66707b); font-size: 10px; max-width: 150px; }
  .empty-hint { color: var(--skin-foot, #66707b); font-size: 12px; }
  .ghost { background: none; border: 1px solid var(--host-line-soft); border-radius: var(--host-radius-control); color: var(--host-text-soft);
           cursor: pointer; font-size: 11px; padding: 2px 6px; }
  .ghost:disabled { opacity: 0.35; cursor: default; }
  .slot :global(.ghost.danger) { color: var(--host-danger); }
</style>
