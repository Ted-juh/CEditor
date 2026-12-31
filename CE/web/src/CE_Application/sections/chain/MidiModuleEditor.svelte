<script>
  /**
   * The settings of one of a part's MIDI modules, below the row of blocks in the Chain tab. The
   * block itself (its order, its switch, removing it) is ChainView's; this is what is inside it.
   */
  import HostConfirmButton from '../HostConfirmButton.svelte';
  import StrumEditor from '../midiModules/StrumEditor.svelte';
  import HumanizeEditor from '../midiModules/HumanizeEditor.svelte';
  import ChordsEditor from '../midiModules/ChordsEditor.svelte';
  import ArpEditor from '../midiModules/ArpEditor.svelte';
  import ResponseEditor from '../midiModules/ResponseEditor.svelte';
  import EchoEditor from '../midiModules/EchoEditor.svelte';
  import KeyEditor from '../midiModules/KeyEditor.svelte';
  import SmallModuleEditors from '../midiModules/SmallModuleEditors.svelte';
  import { BEAT_CHOICES, songKeyOf } from '../../utils/chainView.js';
  import {
    hostState, hostArpStep, hostChordLearn, midiSlotLabels, splitLegacyShaping, setMidiSlotOptions,
    selectArticulation, learnKeyChord, cancelKeyChordLearn, clearKeyChord, hostChordsLive, chordPad, chordStep,
    hostMidiActivity, saveResponseProfile, removeResponseProfile, setPartKey,
  } from '../../stores/instrumentHost.js';

  let { part, slot } = $props();

  let drumKey = $state(36);
  let chain = $derived(part.midiChain ?? []);
  // The scale names the build understands come from the native side, like everywhere else.
  let scales = $derived($hostState.performance.scales);
  // The pictures label time in milliseconds at the tempo actually set.
  let tempo = $derived($hostState.performance.transport?.tempo ?? 120);
  let songKey = $derived(songKeyOf(slot, part));

  const NOTE_NAMES = ['C', 'C#', 'D', 'D#', 'E', 'F', 'F#', 'G', 'G#', 'A', 'A#', 'B'];
  const keyName = (n) => `${NOTE_NAMES[((n % 12) + 12) % 12]}${Math.floor(n / 12) - 1}`;
  const set = (target, fields) => setMidiSlotOptions(part.partId, target.slotId, fields);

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
</script>

<div class="module" data-testid="midi-module"><div class="body">
  {#if slot.type === 'fx'}
    {@const needed = slot.fx.drumNotes?.length ? 3 : 2}
    <button type="button" disabled={chain.length + needed > 8 || $hostState.stageLocked}
            onclick={() => splitLegacyShaping(part.partId, slot.slotId)}>Split Note shaping into modules</button>
    <span class="hint">{chain.length + needed > 8 ? `This split needs ${needed} free MIDI slots.` :
      'Velocity, Key and Chords become separately editable. Chord trigger ranges then follow the output of Key.'}</span>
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
    <ChordsEditor fx={slot.fx} {songKey} set={(fields) => set(slot, fields)} partId={part.partId} slotId={slot.slotId}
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
                scale={{ type: songKey.scale, root: songKey.root }} />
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
</div></div>

<style>
  /* Named, so an editor can lay itself out by the width the dock really gives it. */
  .module { container: module / inline-size; }
  .body { display: flex; flex-wrap: wrap; gap: 8px 14px; width: 100%; font-size: 13px; }
  .mini-field { display: flex; flex-direction: column; gap: 3px; color: var(--skin-label, #9aa5b1); font-size: 12px; }
  .mpe-controls, .mpe-routing { display: flex; flex-wrap: wrap; align-items: flex-end; gap: 8px; width: 100%; }
  .mpe-routing { padding-top: 7px; }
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
  .articulation-trigger span { font: 600 12px var(--host-font-mono, monospace); }
  .articulation-trigger small { color: var(--host-text-dim); font-size: 12px; }
  .module :global(.articulation-remove) { align-self: center; margin-left: auto; }
  .hint { color: var(--host-text-dim, #7f8b96); font-size: 12px; max-width: 420px; }
  .empty-hint { color: var(--skin-foot, #66707b); font-size: 12px; }
  .ghost { background: none; border: 1px solid var(--host-line-soft); border-radius: var(--host-radius-control); color: var(--host-text-soft);
           cursor: pointer; font-size: 12px; padding: 2px 6px; }
  .ghost:disabled { opacity: 0.35; cursor: default; }
  .module :global(.ghost.danger) { color: var(--host-danger); }
</style>
