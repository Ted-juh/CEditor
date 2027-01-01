<script>
  /**
   * The Chain tab: one row of blocks in the order the sound is made — where the notes come from,
   * the modules that change them, the instrument, the effects, and out — and below it the
   * settings of the block you clicked, and nothing else.
   *
   * It shows a part's chain, or a `shared` one: the master's, a return's or a bus's (see
   * sharedChain). Those have no notes and no instrument, but the effects are the same blocks
   * with the same settings, wherever they are.
   *
   * Everything about a block is in one place: its light switches it on and off, dragging it
   * changes the order, + adds one. The settings are laid out wide, because the dock is.
   */
  import { untrack } from 'svelte';
  import ChainPicker from './ChainPicker.svelte';
  import MasterEq from '../MasterEq.svelte';
  import HostConfirmButton from '../HostConfirmButton.svelte';
  import PluginTile from '../PluginTile.svelte';
  import EffectReading from '../EffectReading.svelte';
  import ModulationSources from '../ModulationSources.svelte';
  import ModulationTarget from '../ModulationTarget.svelte';
  import BuildPatternHead from '../performance/BuildPatternHead.svelte';
  import ModuleBar from '../midiModules/ModuleBar.svelte';
  import ScrubValue from '../../components/controls/ScrubValue.svelte';
  import Segmented from '../../components/controls/Segmented.svelte';
  import MidiModuleEditor from './MidiModuleEditor.svelte';
  import PluginSettings from './PluginSettings.svelte';
  import BuiltInEffect from './BuiltInEffect.svelte';
  import { hostPartTitle, hostPartLabel } from '../../utils/hostTargetContext.js';
  import {
    MODULE_HINTS, EFFECT_HINTS, moduleSummary, moduleOn, moduleSwitch, levelToDb, dbToLevel, dbLabel, LEVEL_OFF,
  } from '../../utils/chainView.js';
  import { effectKindOf, effectKindsIn } from '../../utils/effectKinds.js';
  import { effectMeasurements } from '../../stores/hostMeters.js';
  import {
    hostState, hostParameters, hostCanvasDrag, hostModuleActivity, midiSlotTypes, midiSlotLabels,
    addMidiSlot, removeMidiSlot, moveMidiSlot, setMidiSlotBypassed, setMidiSlotOptions, previewMidiModule,
    saveModulePreset, removeModulePreset, setPartMidiSource, midiSourceWouldLoop,
    addEffect, removeEffect, moveEffect, setEffectBypassed, setEffectMix, setEffectFailSilent, setInsertLane,
    setPartMixer, setSendLevel, setMasterEq, setMasterLevel, setPartDestination, setBusDestination, busDestinationWouldLoop,
    setReturnLevel, renameReturn, removeReturn, setBusLevel, renameBus, removeBus, quickLearnParameter, showSurfaceStagePage, reorderIndexForDrop, filterEffects,
  } from '../../stores/instrumentHost.js';

  let {
    part = null, shared = null, selected = $bindable(''), paramTargetId = $bindable(''),
    patterns = false,             // whether this part's drum and line patterns can be edited here
    routingLocked = false,        // Stage Lock, or an edition without the routing extras
    editorOpen = () => false, floatingOnly = () => false,
    onshow = () => {},            // another chain to show: a part's id, 'master', a return's or a bus's
    onaddshared = () => {},       // 'return' or 'bus'
    onparams = () => {}, onrouting = () => {},
    onedit = () => {}, oneffectedit = () => {}, onfloat = () => {},
    ongesture = () => {}, ongestureend = () => {},
  } = $props();

  let parts = $derived($hostState.rack.parts);
  let chainId = $derived(shared?.id ?? part.partId);
  let modules = $derived(shared || part.liveInput ? [] : (part.midiChain ?? []));
  let effects = $derived((shared ?? part).effects ?? []);
  let tempo = $derived($hostState.performance.transport?.tempo ?? 120);
  let sourcePart = $derived(parts.find((p) => p.partId === part?.midiSourcePartId) ?? null);
  let player = $derived($hostState.player === true);
  let partBus = $derived(shared ? null : $hostState.rack.buses.find((b) => b.busId === part.destinationBusId) ?? null);

  // --- which block is open ---------------------------------------------------------------------
  const fixed = $derived(shared ? ['@in', '@addEffect', ...(shared.kind === 'master' ? ['@eq'] : []), '@out']
    : part.liveInput ? ['@input', '@addEffect', '@out']
    : ['@addNote', '@instrument', '@addEffect', '@out', ...(patterns ? ['@drums', '@line'] : [])]);
  const known = (id) => fixed.includes(id) || modules.some((s) => s.slotId === id) || effects.some((e) => e.effectId === id);
  let current = $derived(known(selected) ? selected
    : shared ? (shared.kind === 'master' ? '@eq' : effects[0]?.effectId ?? '@addEffect')
    : part.liveInput ? (effects[0]?.effectId ?? '@out') : '@instrument');
  let slot = $derived(modules.find((s) => s.slotId === current) ?? null);
  let effect = $derived(effects.find((e) => e.effectId === current) ?? null);
  let place = $derived(slot ? modules.indexOf(slot) : effect ? effects.indexOf(effect) : -1);

  // A block just added is the one you want to set.
  let seen = '';
  $effect(() => {
    const ids = [...modules.map((s) => s.slotId), ...effects.map((e) => e.effectId)];
    const before = untrack(() => seen).split(' ');
    seen = [chainId, ...ids].join(' ');
    if (before[0] !== chainId) return;
    const added = ids.filter((id) => !before.includes(id));
    if (added.length === 1) selected = added[0];
  });

  // The page holds one plug-in's settings at a time; this asks for the open block's.
  $effect(() => {
    const id = effect?.hasProcessor ? effect.effectId : current === '@instrument' ? part.partId : '';
    if (id && paramTargetId !== id) paramTargetId = id;
  });
  let settingCount = $derived($hostParameters.partId === paramTargetId
    ? $hostParameters.parameters.filter((p) => !p.id.startsWith('@')).length : 0);

  // A module's light flickers when it changes a note: a count from the host that moved.
  let busy = $state(new Set());
  let counts = {};
  $effect(() => {
    const now = $hostModuleActivity[chainId] ?? {};
    const moved = Object.keys(now).filter((id) => counts[id] !== undefined && now[id] !== counts[id]);
    counts = { ...now };
    if (!moved.length) return;
    busy = new Set([...untrack(() => busy), ...moved]);
    setTimeout(() => { busy = new Set([...busy].filter((id) => !moved.includes(id))); }, 140);
  });

  function switchModule(target, on) {
    const change = moduleSwitch(target, on);
    if (change.options) setMidiSlotOptions(part.partId, target.slotId, change.options);
    if (change.bypassed !== undefined) setMidiSlotBypassed(part.partId, target.slotId, change.bypassed);
  }
  const showOnController = (slotId) => showSurfaceStagePage('chain', { partId: chainId, slotId });

  // --- adding ----------------------------------------------------------------------------------
  let auditioned = '';
  function audition(type, partId = chainId) {
    if (auditioned === type) return;
    auditioned = type;
    previewMidiModule(partId, type);
  }
  $effect(() => {
    const id = chainId;
    if (current !== '@addNote') return;
    return () => audition('', id);
  });
  let effectSearch = $state('');
  let effectKind = $state('');            // '' shows every kind
  let found = $derived(filterEffects($hostState.effectClasses, effectSearch));
  let kinds = $derived(effectKindsIn(found));
  let kindShown = $derived(kinds.some((k) => k.id === effectKind) ? effectKind : '');
  let effectChoices = $derived(kindShown ? found.filter((e) => effectKindOf(e) === kindShown) : found);
  let choiceGroups = $derived([
    { label: 'Made by HoSTage', items: effectChoices.filter((e) => e.builtIn) },
    { label: 'Your plug-ins', items: effectChoices.filter((e) => !e.builtIn) }]);
  $effect(() => { if (current !== '@addEffect') { effectKind = ''; effectSearch = ''; } });
  const focusSelect = (node) => { node.focus({ preventScroll: true }); };

  // --- dragging a block to another place ---------------------------------------------------------
  //
  // Notes stay before the instrument and effects after it, so a block only moves within its own
  // group. reorderIndexForDrop owns the off-by-one when it travels to the right.
  const still = { kind: '', id: '', overId: '', after: false };
  let drag = $state.raw(still);

  function dragStart(event, kind, id, label) {
    drag = { kind, id, overId: '', after: false };
    hostCanvasDrag.set({ kind, id, source: chainId, label });
    event.dataTransfer?.setData('text/plain', id);
    if (event.dataTransfer) event.dataTransfer.effectAllowed = 'copyMove';
  }
  function dragEnd() { drag = still; hostCanvasDrag.set({ kind: '', id: '', label: '' }); }
  const rightHalf = (event) => {
    const box = event.currentTarget.getBoundingClientRect();
    return event.clientX > box.left + box.width / 2;
  };
  function dragOver(event, kind, overId) {
    const fromLibrary = kind === 'insert' && $hostCanvasDrag.kind === 'effect';
    if (!fromLibrary && drag.kind !== kind) return;
    event.preventDefault();
    event.stopPropagation();
    // Must match the source's effectAllowed, or the browser cancels the drop silently.
    if (event.dataTransfer) event.dataTransfer.dropEffect = fromLibrary ? 'copy' : 'move';
    drag = { ...drag, overId, after: rightHalf(event) };
  }
  function drop(event, kind, overId) {
    const list = kind === 'insert' ? effects.map((e) => e.effectId) : modules.map((s) => s.slotId);
    const over = list.indexOf(overId);
    if (kind === 'insert' && $hostCanvasDrag.kind === 'effect') {
      event.preventDefault();
      event.stopPropagation();
      addEffect(chainId, $hostCanvasDrag.id, over + (rightHalf(event) ? 1 : 0));
      dragEnd();
      return;
    }
    if (drag.kind !== kind) return;
    event.preventDefault();
    event.stopPropagation();
    const index = reorderIndexForDrop(list.indexOf(drag.id), over, rightHalf(event));
    if (index >= 0) (kind === 'insert' ? moveEffect(drag.id, index) : moveMidiSlot(part.partId, drag.id, index));
    dragEnd();
  }

  const percent = (v) => Math.round(v * 100);
  const sendOf = (returnId) => part.sends.find((s) => s.returnId === returnId)?.level ?? 0;
  const instrumentName = $derived(!part ? '' : part.hasInstrument ? part.pluginName || 'Instrument'
    : part.hardware ? 'Hardware' : part.unresolved ? `${part.pluginName || 'Instrument'} (missing)` : 'Empty');

  // --- a shared chain: what comes in, and how loud it goes out -----------------------------------
  let returns = $derived($hostState.rack.returns);
  let buses = $derived($hostState.rack.buses);
  let kindName = $derived(shared?.kind === 'bus' ? 'bus' : 'return');
  let level = $derived(!shared ? part.volume : shared.kind === 'master' ? $hostState.product.daw.masterLevel : shared.level);
  function setSharedLevel(gain) {
    if (shared.kind === 'master') setMasterLevel(gain);
    else (shared.kind === 'bus' ? setBusLevel : setReturnLevel)(shared.id, gain);
  }
  // What reaches the master by itself, with the level it arrives at.
  let arriving = $derived(shared?.kind !== 'master' ? [] : [
    ...parts.map((p, i) => ({ to: p.destinationBusId, id: p.partId, name: hostPartLabel(p, i), level: p.volume,
                              set: (volume) => setPartMixer(p.partId, { volume }) })),
    ...buses.map((b) => ({ to: b.destinationBusId, id: b.busId, name: b.name, level: b.level, set: (v) => setBusLevel(b.busId, v) })),
    ...returns.map((r) => ({ to: r.outputPair > 0 ? 'its own output' : '', id: r.returnId, name: r.name, level: r.level, set: (v) => setReturnLevel(r.returnId, v) })),
  ].filter((row) => !row.to));
</script>

{#snippet arrow()}
  <svg class="arrow" viewBox="0 0 22 44" aria-hidden="true"><path d="M2 22H17M12 16l6 6-6 6" /></svg>
{/snippet}

{#snippet block(id, label, sub, options = {})}
  <div class="block" class:selected={current === id} class:off={options.on === false} class:problem={options.problem}
       class:drop-before={drag.overId === id && !drag.after} class:drop-after={drag.overId === id && drag.after}
       class:lifted={drag.id === id} data-testid={options.testid} role="presentation"
       draggable={options.kind ? 'true' : undefined}
       ondragstart={options.kind ? (e) => dragStart(e, options.kind, id, label) : undefined}
       ondragend={options.kind ? dragEnd : undefined}
       ondragover={options.kind ? (e) => dragOver(e, options.kind, id) : undefined}
       ondrop={options.kind ? (e) => drop(e, options.kind, id) : undefined}>
    {#if options.onswitch}
      <button type="button" class="ctl light" role="switch" aria-checked={options.on} aria-label={`${label} on`}
              title={options.on ? 'On: click to switch it off' : 'Off: click to switch it on'}
              onclick={() => options.onswitch(!options.on)}><i class:busy={busy.has(id)} data-testid="slot-light"></i></button>
    {/if}
    <button type="button" class="ctl slot-name" aria-pressed={current === id} title={options.title}
            onclick={() => (selected = id)}>
      {#if options.tile}<PluginTile ceId={options.tile.ceId} name={label} vendor={options.tile.vendor} size={28} />{/if}
      <span class="label">{label}</span>{#if sub}{' '}<span class="sub">{sub}</span>{/if}
    </button>
  </div>
{/snippet}

{#snippet moving(list, move, slotId)}
  <span class="space"></span>
  <button type="button" disabled={place === 0} title="Move it one place to the left" onclick={() => move(place - 1)}>◀ Earlier</button>
  <button type="button" disabled={place === list.length - 1} title="Move it one place to the right" onclick={() => move(place + 1)}>Later ▶</button>
  <button type="button" title="Show this block on the CTRL49" onclick={() => showOnController(slotId)}>Show on CTRL49</button>
{/snippet}

{#snippet power(name, on, set)}
  <Segmented options={[{ value: true, label: 'On' }, { value: false, label: 'Off' }]} value={on} label={`${name} on or off`}
             testid="block-power" onchange={set} />
{/snippet}

{#snippet ownerName()}
  {#if shared.kind === 'master'}<strong>Master</strong>
  {:else}
    <input type="text" class="rename" value={shared.name} aria-label={`Name of this ${kindName}`} title="Rename it" onfocus={(e) => e.currentTarget.select()}
           onchange={(e) => (shared.kind === 'bus' ? renameBus : renameReturn)(shared.id, e.currentTarget.value)} />
  {/if}
{/snippet}

{#snippet removeOwner()}
  <span class="space"></span>
  {#if shared.kind !== 'master'}
    <HostConfirmButton identity={shared.id} title={shared.kind === 'bus' ? 'Remove this bus; its parts go back to the master' : 'Remove this return and what is sent to it'}
                       onclick={() => (shared.kind === 'bus' ? removeBus : removeReturn)(shared.id)}>{`Remove this ${kindName}`}</HostConfirmButton>
  {/if}
{/snippet}

{#snippet levelField(name, value, set, max = 6)}
  <div class="field"><span title={name}>{name}</span>
    <ScrubValue value={levelToDb(value, max === 0 ? 0 : undefined)} min={LEVEL_OFF} {max} step={0.5} fineStep={0.1} format={dbLabel} label={name}
                onchange={(db) => set(dbToLevel(db))} /></div>
{/snippet}

{#snippet windowButtons(id, available, toggle)}
  <button type="button" disabled={!available} onclick={toggle}
          title={floatingOnly(id) ? 'This editor opens in its own window and cannot be docked.' : "The plug-in's own interface"}
          >{editorOpen(id) ? 'Close plug-in window' : 'Open plug-in window'}</button>
  {#if !floatingOnly(id)}
    <button type="button" disabled={!available} aria-label="Plug-in window on its own" title="Show it in a window of its own, outside HoSTage"
            aria-pressed={$hostState.floatingEditorPartIds.includes(id)} onclick={() => onfloat(id)}>⧉</button>
  {/if}
  <button type="button" disabled={!available} onclick={onparams}>All settings{settingCount ? ` (${settingCount})` : ''}</button>
{/snippet}

<div class="chain" data-testid="host-chain">
  <!-- svelte-ignore a11y_no_noninteractive_element_interactions -->
  <nav class="path" aria-label="Signal chain"
       ondragover={(e) => { if ($hostCanvasDrag.kind === 'effect') e.preventDefault(); }}
       ondrop={(e) => { if ($hostCanvasDrag.kind === 'effect') { e.preventDefault(); addEffect(chainId, $hostCanvasDrag.id); dragEnd(); } }}>
    <div class="group"><small>Showing</small>
      <div><ChainPicker rack={$hostState.rack} {chainId} onchange={onshow} /></div>
    </div>
    <span class="line"></span>

    {#if shared}
      <div class="group"><small>Comes in</small><div>
        {@render block('@in', { master: 'Everything', return: 'Sends', bus: 'Parts' }[shared.kind], '')}
      </div></div>
      {@render arrow()}
    {:else}
    {#if part.liveInput}
      <div class="group"><small>Input</small><div>{@render block('@input', hostPartTitle(part), '')}</div></div>
    {/if}
    <!-- Where the notes come from: the keyboard, or another part's chain output, after its zone
         and modules, so an arpeggio on one part can play another. Loops are never offered. -->
    <div class="group" data-testid="host-midi-source"><small>{part.liveInput ? 'Notes for the effects' : 'Notes from'}</small>
      <div><select aria-label="Notes from" value={part.midiSourcePartId}
              title={sourcePart ? "What that part's chain plays, through this part's key zone" : 'What you play'}
              onchange={(e) => setPartMidiSource(part.partId, e.currentTarget.value)}>
        <option value="">{part.liveInput ? 'None' : 'Keyboard'}</option>
        {#each parts.filter((p) => (!p.liveInput || !part.liveInput) && p.partId !== part.partId) as source (source.partId)}
          {@const loops = midiSourceWouldLoop($hostState.rack, part.partId, source.partId)}
          <option value={source.partId} disabled={loops}>{hostPartTitle(source)}{source.liveInput ? ' · its effects’ notes' : ''}{loops ? ' (would loop)' : ''}</option>
        {/each}
      </select></div>
    </div>
    {@render arrow()}

    {#if !part.liveInput}
      <div class="group"><small>Notes (MIDI)</small><div>
        {#each modules as item (item.slotId)}
          {@const on = moduleOn(item)}
          {@render block(item.slotId, midiSlotLabels[item.type], on ? moduleSummary(item, part, tempo) : 'off',
            { kind: 'module', on, onswitch: (v) => switchModule(item, v), testid: 'midi-slot' })}
          {@render arrow()}
        {/each}
        <button type="button" class="ctl add" class:selected={current === '@addNote'} title="Add a note module"
                aria-label="Add a note module" onclick={() => (selected = '@addNote')}>+</button>
      </div></div>
      {@render arrow()}
      <div class="group"><small>Instrument</small><div>
        {@render block('@instrument', instrumentName, '', { problem: part.unresolved,
          tile: part.pluginCeId ? { ceId: part.pluginCeId, vendor: part.pluginVendor } : null })}
      </div></div>
      {@render arrow()}
    {/if}
    {/if}

    <div class="group"><small>Sound (effects)</small><div>
      {#each effects as item (item.effectId)}
        {@render block(item.effectId, item.pluginName || 'Loading…',
          item.unresolved ? 'missing' : item.bypassed ? 'off' : `${percent(item.mix)}%`,
          { kind: 'insert', on: !item.bypassed, onswitch: (v) => setEffectBypassed(item.effectId, !v), problem: item.unresolved,
            title: item.pluginVendor, testid: 'chain-effect', tile: { ceId: item.pluginCeId, vendor: item.pluginVendor } })}
        {@render arrow()}
      {/each}
      <button type="button" class="ctl add" class:selected={current === '@addEffect'} title="Add an effect"
              aria-label="Add an effect" onclick={() => (selected = '@addEffect')}>+</button>
    </div></div>
    {@render arrow()}
    {#if shared?.kind === 'master'}
      {@const eq = $hostState.rack.masterEq}
      <div class="group"><small>Tone</small><div>
        {@render block('@eq', 'Master EQ', eq.enabled ? '' : 'off', { on: eq.enabled, onswitch: (enabled) => setMasterEq({ enabled }) })}
      </div></div>
      {@render arrow()}
    {/if}
    <div class="group"><small>Out</small><div>{@render block('@out', 'Level', dbLabel(levelToDb(level)) + (partBus ? ` · to ${partBus.name}` : ''))}</div></div>

    <span class="space"></span>
    {#if shared || (patterns && !player)}
      <div class="group"><small>For several parts at once</small><div class="patterns">
        <button type="button" title="Effects that several parts share: each part sends as much as you like" data-testid="chain-add-return" onclick={() => onaddshared('return')}>+ Return</button>
        <button type="button" title={`A group: the parts in it go through its effects and its level together.${shared || partBus ? '' : ' This part goes in it.'}`}
                data-testid="chain-add-bus" onclick={() => onaddshared('bus', shared || partBus ? '' : part.partId)}>+ Bus</button>
      </div></div>
    {/if}
    {#if !shared && patterns && !part.liveInput}
      <div class="group after"><small>Patterns for this part</small><div class="patterns">
        {@render block('@drums', 'Drums', '')}{@render block('@line', 'Line', '')}
      </div></div>
    {/if}
  </nav>

  <section class="settings" aria-label="Settings of the chosen block">
    {#if slot}
      {@const name = midiSlotLabels[slot.type]}
      <header><strong>{name}</strong>
        {@render power(name, moduleOn(slot), (on) => switchModule(slot, on))}
        {#if slot.type === 'arp' || slot.type === 'sequencer'}
          <button type="button" class="hold" data-testid="arp-hold" aria-pressed={slot.arp.latch}
                  title="Keeps playing your last chord after you let go. A new chord takes over."
                  onclick={() => setMidiSlotOptions(part.partId, slot.slotId, { latch: !slot.arp.latch })}>Hold</button>
        {/if}
        {#if slot.type !== 'articulation'}
          <ModuleBar {slot} partId={part.partId} presets={$hostState.modulePresets.filter((p) => p.type === slot.type)}
                     set={(fields) => setMidiSlotOptions(part.partId, slot.slotId, fields)}
                     onsave={(preset, settings) => saveModulePreset(slot.type, preset, settings)}
                     onremove={(preset) => removeModulePreset(slot.type, preset)} />
        {/if}
        {@render moving(modules, (index) => moveMidiSlot(part.partId, slot.slotId, index), slot.slotId)}
        <HostConfirmButton identity={JSON.stringify([part.partId, slot.slotId])} title="Remove this module"
                           onclick={() => removeMidiSlot(part.partId, slot.slotId)}>Remove</HostConfirmButton>
      </header>
      {#key slot.slotId}<MidiModuleEditor {part} {slot} />{/key}

    {:else if effect}
      {@const name = effect.pluginName || 'Loading…'}
      <header><strong>{name}</strong>
        {@render power(name, !effect.bypassed, (on) => setEffectBypassed(effect.effectId, !on))}
        {#if !effect.builtIn}{@render windowButtons(effect.effectId, effect.hasProcessor, () => oneffectedit(effect.effectId))}{/if}
        {#if $effectMeasurements[effect.effectId]}<EffectReading reading={$effectMeasurements[effect.effectId]} />{/if}
        {@render moving(effects, (index) => moveEffect(effect.effectId, index), effect.effectId)}
        <HostConfirmButton identity={JSON.stringify([chainId, effect.effectId])} title="Remove this effect"
                           onclick={() => removeEffect(effect.effectId)}>Remove</HostConfirmButton>
      </header>
      <div class="columns">
        <div class="wide">
          {#if effect.hasProcessor && effect.builtIn}
            {#key effect.effectId}<BuiltInEffect {effect} {tempo} onstart={ongesture} onend={ongestureend} />{/key}
          {:else if effect.hasProcessor}
            {#key effect.effectId}<PluginSettings targetId={effect.effectId} {name} onstart={ongesture} onend={ongestureend} />{/key}
          {:else}
            <p class="note">{effect.unresolved ? `${name} is not installed on this computer.` : 'The plug-in is not running.'}</p>
          {/if}
        </div>
        <div class="side">
          <h4>In this chain</h4>
          <div class="fields">
            <div class="field"><span>Mix</span>
              <ScrubValue value={percent(effect.mix)} min={0} max={100} step={1} unit="%" label={`Mix of ${name}`} testid="effect-mix"
                          onchange={(v) => setEffectMix(effect.effectId, v / 100)} /></div>
            {#if !shared && !player}
              <div class="field"><span title="Effects in lane A and lane B run side by side">Lane</span>
                <Segmented options={[{ value: false, label: 'A' }, { value: true, label: 'B' }]} value={!!effect.laneB} label={`Lane of ${name}`}
                           onchange={(b) => { if (!routingLocked) setInsertLane(effect.effectId, b); }} /></div>
            {/if}
            {#if !shared && effects.some((e) => e.laneB)}
              <div class="field"><span>Lane blend</span>
                <ScrubValue value={percent(part.insertBlend ?? 0.5)} min={0} max={100} step={1} format={(v) => `${v}% B`} label="Blend from lane A to lane B"
                            onchange={(v) => { if (!routingLocked) setPartMixer(part.partId, { insertBlend: v / 100 }); }} /></div>
            {/if}
          </div>
          {#if !effect.builtIn}
          <div class="field"><span>If it stops working</span>
            <Segmented options={[{ value: false, label: 'Pass the dry sound' }, { value: true, label: 'Silence' }]} value={!!effect.failSilent}
                       label="If it stops working" onchange={(v) => setEffectFailSilent(effect.effectId, v)} /></div>
          {/if}
          {#if !shared && !player}
            <div class="field"><span>Learn from a pedal</span>
              <div class="buttons">
                <button type="button" disabled={routingLocked} title="Then press a footswitch: it turns this effect on and off"
                        onclick={() => quickLearnParameter(part.partId, `@bypass:${effect.effectId}`, 'stomp')}>On / off</button>
                <button type="button" disabled={routingLocked} title="Then move an expression pedal: it sets the mix"
                        onclick={() => quickLearnParameter(part.partId, `@wet:${effect.effectId}`)}>Mix</button>
              </div></div>
          {/if}
        </div>
      </div>

    {:else if current === '@instrument'}
      <header><strong>{instrumentName}</strong>
        {#if part.hasInstrument}
          {@render windowButtons(part.partId, part.hasInstrument, () => onedit(part))}
        {/if}
        <span class="space"></span>
        <button type="button" onclick={() => showOnController('@instrument')}>Show on CTRL49</button>
      </header>
      {#if part.hasInstrument}
        {#key part.partId}<PluginSettings targetId={part.partId} name={instrumentName} onstart={ongesture} onend={ongestureend} />{/key}
      {:else if part.hardware}
        <p class="note">This part plays an instrument outside the computer. <button type="button" onclick={onrouting}>Its connections are in Routing</button></p>
      {:else}
        <p class="note">{part.unresolved ? `${part.pluginName || 'The instrument'} is not installed on this computer.` : 'No instrument yet.'} Drag one onto the part, or click Load beside it in the list.</p>
      {/if}

    {:else if current === '@input'}
      <header><strong>{hostPartTitle(part)}</strong><button type="button" onclick={onrouting}>Input settings are in Routing</button>
        <span class="space"></span><button type="button" onclick={() => showOnController('@input')}>Show on CTRL49</button></header>

    {:else if current === '@addNote'}
      <header><strong>Add a note module</strong>
        <span class="note">{modules.length >= 8 ? 'This part has eight, the most it can hold.' : 'It changes the notes before they reach the instrument. Hold a key and point at one to hear it.'}</span></header>
      <div class="choices" role="group" aria-label="Note modules" onpointerleave={() => audition('')}>
        {#each midiSlotTypes.filter((type) => type !== 'fx') as type (type)}
          <button type="button" class="ctl choice" data-module-type={type} disabled={modules.length >= 8}
                  onfocus={() => audition(type)} onpointerenter={() => audition(type)}
                  onclick={() => { addMidiSlot(part.partId, type, true); audition(''); }}>
            <b>{midiSlotLabels[type]}</b><span>{MODULE_HINTS[type]}</span></button>
        {/each}
      </div>

    {:else if current === '@addEffect'}
      <header><strong>Add an effect</strong>
        <input type="search" placeholder="Search effects…" aria-label="Search effects" bind:value={effectSearch} use:focusSelect
               onfocus={(e) => e.currentTarget.select()}
               onkeydown={(e) => { if (e.key === 'Enter' && effectChoices.length === 1) addEffect(chainId, effectChoices[0].ceId); }} />
      </header>
      <div class="kinds" role="group" aria-label="Kind of effect">
        <button type="button" class="ctl" aria-pressed={!kindShown} onclick={() => (effectKind = '')}>All</button>
        {#each kinds as kind (kind.id)}
          <button type="button" class="ctl" aria-pressed={kindShown === kind.id} onclick={() => (effectKind = kind.id)}>{kind.label} <i>{kind.count}</i></button>
        {/each}
      </div>
      <div class="many">
        {#each choiceGroups as group (group.label)}
          {#if group.items.length}
            <h4>{group.label}</h4>
            <div class="choices" role="group" aria-label={group.label}>
              {#each group.items as item (item.ceId)}
                <button type="button" class="ctl choice" data-effect-class={item.ceId} onclick={() => addEffect(chainId, item.ceId)}>
                  <b>{item.name}</b><span>{item.builtIn ? EFFECT_HINTS[item.ceId] : item.vendor}</span></button>
              {/each}
            </div>
          {/if}
        {/each}
        {#if !effectChoices.length}<p class="note">Nothing matches the search.</p>{/if}
        {#if !$hostState.effectClasses.some((e) => !e.builtIn)}<p class="note">No effect plug-ins found yet. Scan for them in Health.</p>{/if}
      </div>

    {:else if current === '@eq'}
      <MasterEq />

    {:else if current === '@in'}
      <header>{@render ownerName()}
        <span class="note">{{ master: 'What goes straight to the master, and how loud each one is.',
                              return: 'How much each part sends here. The part itself stays as loud as it was.',
                              bus: 'Click the parts that go through this bus.' }[shared.kind]}</span>
        {@render removeOwner()}</header>
      {#if shared.kind === 'bus'}
        <div class="members">
          {#each parts as p, i (p.partId)}
            {@const here = p.destinationBusId === shared.id}
            <button type="button" class="ctl" aria-pressed={here} onclick={() => setPartDestination(p.partId, here ? '' : shared.id)}>{hostPartLabel(p, i)}</button>
          {/each}
          {#each buses.filter((b) => b.busId !== shared.id) as b (b.busId)}
            {@const here = b.destinationBusId === shared.id}
            <button type="button" class="ctl" aria-pressed={here} disabled={!here && busDestinationWouldLoop($hostState.rack, b.busId, shared.id)}
                    onclick={() => setBusDestination(b.busId, here ? '' : shared.id)}>{b.name}</button>
          {/each}
        </div>
      {:else}
        <div class="fields named">
          {#if shared.kind === 'return'}
            {#each parts as p, i (p.partId)}
              {@render levelField(hostPartLabel(p, i), p.sends.find((s) => s.returnId === shared.id)?.level ?? 0, (v) => setSendLevel(p.partId, shared.id, v), 0)}
            {/each}
          {:else}
            {#each arriving as row (row.id)}{@render levelField(row.name, row.level, row.set)}{/each}
          {/if}
        </div>
      {/if}
      {#if !parts.length}<p class="note">There are no parts yet.</p>{/if}

    {:else if current === '@out' && shared}
      <header>{@render ownerName()}{@render removeOwner()}</header>
      <div class="fields">
        {@render levelField('Level', level, setSharedLevel)}
        {#if shared.kind === 'bus'}
          <label class="field"><span>Goes to</span>
            <select value={shared.destinationBusId} onchange={(e) => setBusDestination(shared.id, e.currentTarget.value)}>
              <option value="">Master</option>
              {#each buses.filter((b) => !busDestinationWouldLoop($hostState.rack, shared.id, b.busId)) as b (b.busId)}<option value={b.busId}>{b.name}</option>{/each}
            </select></label>
        {/if}
      </div>
      {#if shared.kind === 'master'}<p class="note after">The effects delay the sound by {$hostState.rack.masterLatencyMs.toFixed(1)} ms.</p>{/if}

    {:else if current === '@out'}
      <header><strong>Out</strong><span class="space"></span>
        <button type="button" onclick={() => showOnController('@out')}>Show on CTRL49</button></header>
      <div class="columns">
        <div class="fields">
          <ModulationTarget targetId={part.partId} parameterId="@gain" label="Level">
            <div class="field"><span>Level</span>
              <ScrubValue value={levelToDb(part.volume)} min={LEVEL_OFF} max={6} step={0.5} fineStep={0.1} format={dbLabel} label="Level" testid="chain-level"
                          onchange={(db) => setPartMixer(part.partId, { volume: dbToLevel(db) })} /></div>
          </ModulationTarget>
          {#if $hostState.rack.buses.length}
            {@const places = [{ value: '', label: 'Master' }, ...$hostState.rack.buses.map((b) => ({ value: b.busId, label: b.name }))]}
            <div class="field" data-testid="part-goes-to"><span>Goes to</span>
              {#if places.length < 5}
                <Segmented options={places} value={part.destinationBusId || ''} label="Goes to" onchange={(id) => setPartDestination(part.partId, id)} />
              {:else}
                <select aria-label="Goes to" value={part.destinationBusId || ''} onchange={(e) => setPartDestination(part.partId, e.currentTarget.value)}>
                  {#each places as place (place.value)}<option value={place.value}>{place.label}</option>{/each}
                </select>
              {/if}</div>
          {/if}
          {#if parts.length > 1}
            <label class="field"><span>Duck under</span>
              <select disabled={routingLocked} value={part.duckSourcePartId || ''} title="Gets quieter while the other part plays"
                      onchange={(e) => setPartMixer(part.partId, { duckSourcePartId: e.currentTarget.value })}>
                <option value="">Off</option>
                {#each parts.filter((p) => p.partId !== part.partId) as key (key.partId)}
                  <option value={key.partId}>{hostPartLabel(key, parts.indexOf(key))}</option>
                {/each}
              </select></label>
            {#if part.duckSourcePartId}
              <div class="field"><span>By at most</span>
                <ScrubValue value={part.duckDepthDb ?? 12} min={0} max={36} unit="dB" label="Most it ducks"
                            onchange={(v) => { if (!routingLocked) setPartMixer(part.partId, { duckDepthDb: v }); }} /></div>
            {/if}
          {/if}
        </div>
        <div class="side">
          <h4>Sent to the shared effects</h4>
          <div class="fields">
            {#each $hostState.rack.returns as ret (ret.returnId)}
              <ModulationTarget targetId={part.partId} parameterId={'@send:' + ret.returnId} label={ret.name}>
                <div class="field"><span>{ret.name}</span>
                  <div class="buttons">
                    <ScrubValue value={levelToDb(sendOf(ret.returnId), 0)} min={LEVEL_OFF} max={0} step={0.5} fineStep={0.1} format={dbLabel} label={`Send to ${ret.name}`}
                                onchange={(db) => setSendLevel(part.partId, ret.returnId, dbToLevel(db))} />
                    {#if !player}<button type="button" disabled={routingLocked}
                      title="Then press a pad or pedal: the send is open while you hold it"
                      onclick={() => quickLearnParameter(part.partId, '@send:' + ret.returnId, 'throw')}>Learn a throw</button>{/if}
                  </div></div>
              </ModulationTarget>
            {:else}<button type="button" title="Effects that several parts share" onclick={() => onaddshared('return')}>+ Return</button>{/each}
          </div>
        </div>
        <div class="side"><h4>Movement: drag one onto a value</h4><ModulationSources /></div>
      </div>

    {:else}
      {#key part.partId + current}<BuildPatternHead {part} open={current.slice(1)} />{/key}
    {/if}
  </section>
</div>

<style>
  .chain { display: flex; flex-direction: column; min-width: 0; font-size: 14px; }
  .path { display: flex; align-items: flex-end; overflow-x: auto; padding: 0 0 11px; border-bottom: 1px solid var(--host-line-soft, #2c353e); }
  .group { display: flex; flex-direction: column; gap: 5px; flex: none; }
  .group > small { font-size: 12px; line-height: 15px; color: var(--host-text-dim, #8d99a5); }
  .group > div { display: flex; align-items: center; height: 44px; }
  .group select { height: 44px; max-width: 190px; font-size: 14px; }
  .patterns { gap: 6px; }
  .after { margin-left: 18px; }
  .line { align-self: stretch; width: 1px; flex: none; margin: 0 18px; background: var(--host-line-soft, #2c353e); }
  .space { flex: 1; min-width: 14px; }
  .arrow { width: 22px; height: 44px; flex: none; margin: 0 2px; }
  .arrow path { fill: none; stroke: var(--host-text-faint, #7f8c98); stroke-width: 2; }

  .block { display: flex; align-items: center; height: 44px; box-sizing: border-box; border: 1px solid var(--host-line, #3b4652);
           border-radius: 6px; background: var(--host-surface-raised, #20272e); }
  .block[draggable='true'] { cursor: grab; }
  .block:hover { border-color: var(--host-line-strong, #526170); }
  .block.off { border-style: dashed; background: none; }
  .block.off .label { color: var(--host-text-dim, #7f8b96); }
  .block.problem .label { color: var(--host-danger, #d98c8c); }
  .block.selected { border: 1px solid var(--host-accent-strong, #79b9ee); box-shadow: 0 0 0 1px var(--host-accent-strong, #79b9ee);
                    background: var(--host-accent-surface, #243746); }
  .block.lifted { opacity: .45; }
  /* Where a dragged block will land, drawn as a shadow so nothing shifts under the pointer. */
  .block.drop-before { box-shadow: -4px 0 0 0 var(--host-accent, #5b9bd5); }
  .block.drop-after { box-shadow: 4px 0 0 0 var(--host-accent, #5b9bd5); }
  .slot-name { display: flex; align-items: center; gap: 8px; height: 100%; max-width: 270px; padding: 0 13px; border: 0; background: none;
               font: 500 14px var(--host-font, sans-serif); color: var(--host-text, #d9e0e6); cursor: inherit; }
  .block:not([draggable]) .slot-name { cursor: pointer; }
  .label { white-space: nowrap; overflow: hidden; text-overflow: ellipsis; flex: 0 0 auto; max-width: 190px; }
  .sub { flex: 0 1 auto; min-width: 24px; font-size: 13px; font-weight: 400; color: var(--host-text-dim, #8d99a5);
         white-space: nowrap; overflow: hidden; text-overflow: ellipsis; }
  .light { width: 32px; height: 100%; margin-right: -13px; padding: 0; border: 0; background: none; cursor: pointer; display: grid; place-items: center; flex: none; }
  .light i { width: 12px; height: 12px; box-sizing: border-box; border-radius: 50%; border: 2px solid var(--host-text-faint, #65717c); }
  .light[aria-checked='true'] i { border: 0; background: var(--host-active, #58a879); box-shadow: 0 0 6px var(--host-active, #58a879); }
  .light[aria-checked='true'] i.busy { background: #b5ffd2; box-shadow: 0 0 10px #8cf5b5; }
  .add { width: 34px; height: 34px; padding: 0; border: 1px dashed var(--host-line-strong, #56626e); border-radius: 50%; background: none;
         font-size: 19px; line-height: 1; color: var(--host-text-soft, #aab5be); cursor: pointer; }
  .add:hover, .add.selected { border-color: var(--host-accent-strong, #79b9ee); color: var(--host-accent-strong, #79b9ee); background: var(--host-accent-surface, #243746); }
  .slot-name:focus-visible, .light:focus-visible, .add:focus-visible, .choice:focus-visible { outline: 2px solid var(--host-accent-strong, #79b9ee); outline-offset: -2px; }

  .settings { padding-top: 10px; min-width: 0; }
  header { display: flex; align-items: center; flex-wrap: wrap; gap: 8px; margin-bottom: 10px; }
  header strong { font-size: 16px; margin-right: 6px; }
  header input { width: 260px; height: 32px; box-sizing: border-box; font-size: 14px; }
  .columns { display: flex; flex-wrap: wrap; gap: 14px 24px; align-items: flex-start; }
  .wide { flex: 1 1 700px; min-width: 0; }
  .side { display: flex; flex-direction: column; gap: 9px; padding-left: 22px; border-left: 1px solid var(--host-line-soft, #2c353e); }
  h4 { margin: 0; font-size: 13px; line-height: 18px; font-weight: 500; color: var(--host-text-soft, #aab5be); }
  .fields { display: flex; flex-wrap: wrap; gap: 9px 14px; align-items: flex-end; }
  .field { display: flex; flex-direction: column; gap: 3px; align-items: flex-start; }
  .field > span { font-size: 12px; line-height: 15px; color: var(--host-text-dim, #8d99a5); }
  .field :global(.scrub) { width: 100px; min-height: 32px; font-size: 13px; }
  .field select { height: 32px; max-width: 200px; }
  .named .field { width: 150px; }
  .named .field > span { max-width: 100%; overflow: hidden; text-overflow: ellipsis; white-space: nowrap; }
  .rename { width: 180px; font-size: 15px; font-weight: 600; }
  .members { display: flex; flex-wrap: wrap; gap: 8px; }
  .members button { height: 36px; padding: 0 14px; border: 1px solid var(--host-line, #3b4652); border-radius: 5px; cursor: pointer;
                    background: var(--host-surface-raised, #20272e); font: 500 13px var(--host-font, sans-serif); color: var(--host-text-soft, #aab5be); }
  .members button:hover:enabled { border-color: var(--host-accent, #5b9bd5); }
  .hold[aria-pressed='true'] { border-color: var(--host-accent, #5b9bd5); background: var(--host-accent-surface, #243746); color: var(--host-accent-strong, #79b9ee); }
  .members button[aria-pressed='true'] { border-color: var(--host-accent, #5b9bd5); background: var(--host-accent-surface, #243746); color: var(--host-accent-strong, #79b9ee); }
  .members button:disabled { opacity: .45; cursor: default; }
  .buttons { display: flex; gap: 6px; align-items: center; }
  .note.after { margin-top: 12px; }
  .note { margin: 0; font-size: 13px; color: var(--host-text-dim, #8d99a5); }
  .choices { display: grid; grid-template-columns: repeat(auto-fill, minmax(230px, 1fr)); gap: 8px; }
  /* A plug-in collection can be any size: the list scrolls, the dock does not. */
  .many { max-height: 236px; overflow-y: auto; }
  .many h4 { margin: 0 0 6px; }
  .many .choices + h4 { margin-top: 12px; }
  .kinds { display: flex; flex-wrap: wrap; gap: 6px; margin-bottom: 10px; }
  .kinds button { height: 32px; padding: 0 12px; border-radius: 4px; border: 1px solid var(--host-line, #3b4652); background: var(--host-surface-raised, #20272e);
                  font: 500 13px var(--host-font, sans-serif); color: var(--host-text-soft, #aab5be); cursor: pointer; }
  .kinds button:hover { border-color: var(--host-accent, #5b9bd5); }
  .kinds button[aria-pressed='true'] { border-color: var(--host-accent, #5b9bd5); background: var(--host-accent-surface, #243746); color: var(--host-accent-strong, #79b9ee); }
  .kinds i { font-style: normal; font-weight: 400; color: var(--host-text-dim, #8d99a5); }
  .choice { display: flex; flex-direction: column; gap: 2px; align-items: flex-start; padding: 8px 12px; text-align: left; cursor: pointer;
            border: 1px solid var(--host-line-soft, #2c353e); border-radius: 5px; background: var(--host-surface-raised, #20272e);
            font: 13px var(--host-font, sans-serif); color: var(--host-text-dim, #8d99a5); }
  .choice b { font-size: 14px; font-weight: 500; color: var(--host-text, #d9e0e6); }
  .choice:hover:not(:disabled) { border-color: var(--host-accent, #5b9bd5); background: var(--host-accent-surface, #243746); }
  .choice:disabled { opacity: .45; cursor: default; }
</style>
