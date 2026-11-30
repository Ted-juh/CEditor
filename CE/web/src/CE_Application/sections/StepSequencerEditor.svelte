<script>
  // Step Sequencer — steps, tempo, direction, and the track list.
  //
  // The tempo note is load-bearing and is written into the UI rather than left in a design doc:
  // free-running, this clock is WALL-CLOCK, so a sequence at 120 BPM runs at 120 BPM on its own and
  // drifts against a DAW's transport. Somebody will otherwise discover it during a take.
  //
  // It is now a caveat about a SETTING rather than about the component, and it appears only when
  // that setting is off. It used to say tempo-sync "needs MIDI clock in, which does not exist yet",
  // which stopped being true when the shared transport landed — and a warning that names a missing
  // feature the app has since grown is worse than no warning, because the reader believes it.
  import { getSection, updateControlProperty } from '../stores/controls.js';
  import { componentListWithElement } from '../utils/componentElements.js';
  import { STEP_DIRECTION, STEP_DIVISIONS } from '../utils/stepSequencerLayout.js';
  import PropertyCell from '../properties/PropertyCell.svelte';
  import NumberCell from '../properties/NumberCell.svelte';
  import PropertySection from '../properties/PropertySection.svelte';
  import PropertyToggle from '../properties/PropertyToggle.svelte';
  import SwatchCluster from '../properties/SwatchCluster.svelte';
  import OpenInDock from '../properties/OpenInDock.svelte';
  import Grid3x3 from 'lucide-svelte/icons/grid-3x3';
  import Rows3 from 'lucide-svelte/icons/rows-3';
  import Palette from 'lucide-svelte/icons/palette';
  import Activity from 'lucide-svelte/icons/activity';
  import { STEP_PLAYHEAD_STYLES, STEP_PLAYHEAD_LABELS, STEP_TRIGGERS, STEP_TRIGGER_LABELS } from '../utils/stepSequencerMotion.js';

  import { PERFORMANCE_FORMS } from '../utils/performanceShapes.js';
  let { control = null } = $props();

  let core = $derived(getSection(control, 'Core'));
  let q = $derived(getSection(control, 'StepSequencer'));
  let tracks = $derived(Array.isArray(q?.tracks) ? q.tracks : []);

  function set(prop, value) {
    if (!core?.id) return;
    updateControlProperty(core.id, `StepSequencer.${prop}`, value);
  }
  function toggle(prop) { set(prop, !(q?.[prop] === true)); }
  function setTracks(next) { set('tracks', next); }
  function addTrack() { setTracks(componentListWithElement('StepSequencer', 'tracks', tracks, q)); }
  function updateTrack(index, key, value) {
    setTracks(tracks.map((t, i) => (i === index ? { ...t, [key]: value } : t)));
  }
  function removeTrack(index) {
    const next = [...tracks];
    next.splice(index, 1);
    // Never down to nothing: a sequencer with no tracks is a grid with no rows, and there is no
    // control left on screen to add one back with.
    setTracks(next.length ? next : tracks);
  }
</script>

<!--
  The way into the dock tab that covers this editor, in PropertySection's `tools` slot.
  Until this button existed the tab could not be reached from the properties panel at all —
  you had to find it in the dock strip yourself and press "Use selection".
  utils/dockOpeners.js has the reasoning and the registry.
-->
{#snippet openDesignerTab()}
  <OpenInDock tab="designer" controlId={core?.id ?? ''} what="this pattern" compact />
{/snippet}

{#if q}
  <PropertySection title="Sequence" icon={Grid3x3} tools={openDesignerTab}>
    <PropertyCell label="Cell shape" span={2}><select class="val" value={q.cellForm ?? 'rect'} onchange={(e)=>set('cellForm',e.target.value)}>{#each PERFORMANCE_FORMS as [id,name]}<option value={id}>{name}</option>{/each}</select></PropertyCell>
    <NumberCell label="Steps" min={1} max={64} step={1} value={q.steps ?? 16} onchange={(v) => set('steps', v)} />
    <PropertyCell label="Follow transport" span={2} hint="Take the tempo and the step boundaries from the panel's shared transport, the way the Arp and the Phrase do. Off, this sequence runs on its own BPM below.">
      <PropertyToggle value={q.syncToTransport === true} onchange={(next) => set('syncToTransport', next)} />
    </PropertyCell>
    {#if q.syncToTransport !== true}
      <NumberCell label="Tempo (BPM)" min={20} max={300} step={1} value={q.bpm ?? 120} onchange={(v) => set('bpm', v)} />
    {/if}
    <PropertyCell label="Division" span={2} hint="How many steps fill a beat.">
      <select class="val" value={q.division ?? '1/16'} onchange={(event) => set('division', event.target.value)}>
        {#each Object.keys(STEP_DIVISIONS) as division}<option value={division}>{division}</option>{/each}
      </select>
    </PropertyCell>
    <PropertyCell label="Direction" span={2} hint="Ping-pong turns at the ends without repeating them — repeating makes a 16-step pattern sound 30 steps long with two stutters in it.">
      <select class="val" value={q.direction ?? 'forward'} onchange={(event) => set('direction', event.target.value)}>
        {#each Object.values(STEP_DIRECTION) as direction}<option value={direction}>{direction}</option>{/each}
      </select>
    </PropertyCell>
    <NumberCell label="Gate %" min={1} max={99} step={1} value={q.gate ?? 60} onchange={(v) => set('gate', v)} />
    <NumberCell label="Beat line every" min={1} max={16} step={1} value={q.beatEvery ?? 4} onchange={(v) => set('beatEvery', v)} />
    <PropertyCell label="Running" span={2} hint="Starts the playhead in preview and in the exported plugin.">
      <PropertyToggle value={q.running === true} onchange={(next) => set('running', next)} />
    </PropertyCell>
    <PropertyCell label="Editable" span={2} hint="In Preview and the player, a click switches a step and a drag paints a run of them. Off: the pattern is changed only here and in the Designer.">
      <PropertyToggle value={q.editable !== false} onchange={(next) => set('editable', next)} />
    </PropertyCell>
    {#if q.syncToTransport !== true}
      <PropertyCell label="" span={4} compact>
        <p class="tempo-note">The clock is wall-clock. This sequence runs at its own tempo and will
          drift against a DAW's transport. Turn on <b>Follow transport</b> to lock it to the panel's
          shared clock instead.</p>
      </PropertyCell>
    {/if}
  </PropertySection>

  <PropertySection title="Tracks" icon={Rows3}>
    {#snippet tools()}
      <button type="button" class="hdr-btn" title="Add track" onclick={addTrack}>+ Add</button>
    {/snippet}
    <PropertyCell label="" span={4} hint="One row per track. The note is what the row sends; the colour is how its lit cells read." compact>
      <div class="tracks">
        {#each tracks as track, index (track.id ?? index)}
          <div class="track-row">
            <input
              class="val name" type="text" value={track.label ?? `Track ${index + 1}`}
              onchange={(event) => updateTrack(index, 'label', event.target.value)}
            />
            <input
              class="val num" type="number" min="0" max="127" value={track.note ?? 36}
              title="Note"
              onchange={(event) => updateTrack(index, 'note', Number(event.target.value))}
            />
            <input
              class="val num" type="number" min="1" max="16" value={track.channel ?? 10}
              title="Channel"
              onchange={(event) => updateTrack(index, 'channel', Number(event.target.value))}
            />
            <button
              type="button" class="mute" class:on={track.muted === true} title="Mute"
              onclick={() => updateTrack(index, 'muted', !(track.muted === true))}
            >M</button>
            <button type="button" class="remove" title="Remove" onclick={() => removeTrack(index)}>×</button>
          </div>
        {/each}
      </div>
    </PropertyCell>
  </PropertySection>

  <PropertySection title="Colours" icon={Palette}>
    <PropertyCell label="" span={4} compact>
      <SwatchCluster swatches={[
        { key: 'cellColour', label: 'Cell', value: q.cellColour ?? 'FF1E1E24', target: { type: 'control', controlId: core?.id, path: 'StepSequencer.cellColour' } },
        { key: 'cellOnColour', label: 'On', value: q.cellOnColour ?? 'FF5B9BD5', target: { type: 'control', controlId: core?.id, path: 'StepSequencer.cellOnColour' } },
        { key: 'playheadColour', label: 'Playhead', value: q.playheadColour ?? '885B9BD5', target: { type: 'control', controlId: core?.id, path: 'StepSequencer.playheadColour' } },
        { key: 'gridColour', label: 'Beat lines', value: q.gridColour ?? 'FF2E2E36', target: { type: 'control', controlId: core?.id, path: 'StepSequencer.gridColour' } },
        { key: 'labelColour', label: 'Labels', value: q.labelColour ?? 'FFB9B9B9', target: { type: 'control', controlId: core?.id, path: 'StepSequencer.labelColour' } },
      ]} />
    </PropertyCell>
  </PropertySection>

  <!-- Drawn in Preview and the player only, never sent (utils/stepSequencerMotion.js). -->
  <PropertySection title="Motion" icon={Activity}>
    <PropertyCell label="Playhead" span={2} hint="How the step it is on is shown.">
      <select class="val" value={q.playheadStyle ?? 'column'} onchange={(e) => set('playheadStyle', e.currentTarget.value)}>
        {#each STEP_PLAYHEAD_STYLES as style (style)}<option value={style}>{STEP_PLAYHEAD_LABELS[style]}</option>{/each}
      </select>
    </PropertyCell>
    <PropertyCell label="Glide" span={1} hint="The playhead slides to the next step instead of jumping.">
      <PropertyToggle value={q.glide === true} onchange={() => toggle('glide')} />
    </PropertyCell>
    <PropertyCell label="Comet" span={1} hint="The steps just played fade out behind the playhead.">
      <PropertyToggle value={q.comet === true} onchange={() => toggle('comet')} />
    </PropertyCell>
    <PropertyCell label="As a step plays" span={2} hint="What its lit cells do as the step plays.">
      <select class="val" value={q.trigger ?? 'none'} onchange={(e) => set('trigger', e.currentTarget.value)}>
        {#each STEP_TRIGGERS as trigger (trigger)}<option value={trigger}>{STEP_TRIGGER_LABELS[trigger]}</option>{/each}
      </select>
    </PropertyCell>
    <PropertyCell label="Row light" span={2} hint="The name of each row that plays lights in its colour.">
      <PropertyToggle value={q.rowLight === true} onchange={() => toggle('rowLight')} />
    </PropertyCell>
    <PropertyCell label="Beat flash" span={1} hint="The beat lines flash as the playhead reaches them.">
      <PropertyToggle value={q.beatFlash === true} onchange={() => toggle('beatFlash')} />
    </PropertyCell>
    <PropertyCell label="Downbeat" span={1} hint="Step one is marked, and glows as the pattern comes round.">
      <PropertyToggle value={q.downbeat === true} onchange={() => toggle('downbeat')} />
    </PropertyCell>
    <PropertyCell label="Sweep" span={1} hint="A wash sweeps across the grid as the pattern starts again.">
      <PropertyToggle value={q.cycleSweep === true} onchange={() => toggle('cycleSweep')} />
    </PropertyCell>
    <PropertyCell label="Tall" span={1} hint="Each lit cell is as tall as it is hard, rather than fainter. Square cells only.">
      <PropertyToggle value={q.velocityHeight === true} onchange={() => toggle('velocityHeight')} />
    </PropertyCell>
    <PropertyCell label="Step" span={1} hint="The step it is on, of how many, above the track names.">
      <PropertyToggle value={q.stepCount === true} onchange={() => toggle('stepCount')} />
    </PropertyCell>
    <PropertyCell label="Notes" span={1} hint="The notes it plays thrown up from their cells.">
      <PropertyToggle value={q.notesThrown === true} onchange={() => toggle('notesThrown')} />
    </PropertyCell>
    <PropertyCell label="Bar & beat" span={1} hint="Bar, beat and step, as a DAW counts them, below the track names.">
      <PropertyToggle value={q.barBeat === true} onchange={() => toggle('barBeat')} />
    </PropertyCell>
    <PropertyCell label="Step pop" span={1} hint="A step pops as you switch it on, and shrinks away as you switch it off.">
      <PropertyToggle value={q.stepPop === true} onchange={() => toggle('stepPop')} />
    </PropertyCell>
    <PropertyCell label="Trail" span={1} hint="The steps you paint across stay outlined a moment.">
      <PropertyToggle value={q.paintTrail === true} onchange={() => toggle('paintTrail')} />
    </PropertyCell>
    <PropertyCell label="Demo" span={1} hint="In Preview only: it walks its own pattern by itself, drawn and never sent, while it is not Running. Never in an exported plug-in.">
      <PropertyToggle value={q.demo === true} onchange={() => toggle('demo')} />
    </PropertyCell>
  </PropertySection>
{/if}

<style>
  .tempo-note { color: #F2C94C; font-size: 10.5px; line-height: 1.5; margin: 0; }
  .tracks { display: flex; flex-direction: column; gap: 4px; }
  .track-row { display: flex; align-items: center; gap: 4px; }
  .track-row .name { flex: 1; min-width: 0; }
  .track-row .num { flex: 0 0 54px; text-align: right; }
  .mute, .remove {
    background: #262630; border: 1px solid #3A3A44; border-radius: 3px; color: #999;
    font-family: inherit; font-size: 10px; padding: 2px 6px; cursor: pointer;
  }
  .mute.on { background: #6A3A3A; border-color: #8A4A4A; color: #FFD; }
  .remove:hover { color: #E57373; }
</style>
