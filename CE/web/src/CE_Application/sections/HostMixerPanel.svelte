<script>
  import ModulationSources from './ModulationSources.svelte';
  import ModulationTarget from './ModulationTarget.svelte';
  import HostConfirmButton from './HostConfirmButton.svelte';
  import { onMount } from 'svelte';

  // An effect clicked, or + (`@addEffect`), and whose it is: a part, a bus, a return or 'master'.
  let { onOpenEffect = () => {} } = $props();

  /**
   * HostMixerPanel.svelte — the whole rack as one mixing desk.
   *
   * Every number here already lived in the host state (part faders, sends, returns, the
   * master, CPU); what was missing was the view a keyboard player actually mixes on: strips
   * side by side instead of controls scattered per-part. Nothing keeps its own state — every
   * control sends the same command the part rows send, and the next state push is what gets
   * drawn. The dB readouts are display only: the model stays linear 0..2 like everywhere
   * else, because two representations of one fader is how mixes drift.
   */
  import {
    hostAudioDevices, hostCanvasDrag, addEffect, transferChainBlock, hostState, focusRackPart, setPartMixer, setSendLevel, setMonitorSend, setMonitorPan, setReturnLevel, setPreFaderSend, setReturnOutput, listenStrip,
    setMasterLevel, setPartOutputPair,
    addBus, removeBus, renameBus, setBusLevel, setBusDestination, setPartDestination,
    busDestinationWouldLoop, setGroupSwitch, setEffectBypassed, startFeedbackFinder, stopFeedbackFinder, applyFeedbackNotch, clearFeedbackNotch,
  } from '../stores/instrumentHost.js';
  import DeskTalkbackButton from './DeskTalkbackButton.svelte';
  import DeskChannelStrip from './DeskChannelStrip.svelte';
  import HostPartIdentity from './HostPartIdentity.svelte';
  import { hostPartLabel } from '../utils/hostTargetContext.js';
  import HostStereoMeter from './HostStereoMeter.svelte';
  import Knob from '../components/controls/Knob.svelte';
  import { hostMeters, advanceHostMeters, resetHostMeterPeaks } from '../stores/hostMeters.js';
  import { meterDbText } from '../utils/mixerMeters.js';

  // Release the display smoothly, including if audio or bridge delivery stops. The timer
  // exists only while Mixer is mounted; native packets keep the peak memory across views.
  onMount(() => {
    advanceHostMeters();
    const timer = window.setInterval(advanceHostMeters, 33);
    return () => window.clearInterval(timer);
  });

  let parts = $derived($hostState.rack.parts);
  const focused = $derived(parts.find(part=>part.partId === $hostState.rack.focusedPartId));
  let returns = $derived($hostState.rack.returns);
  let buses = $derived($hostState.rack.buses);
  let outputPairs = $derived($hostState.product.daw.outputPairs);

  let bank = $state('All');
  let mixId = $state('');
  const monitors = $derived(returns.filter(chain => chain.outputPair > 0));
  const mix = $derived(monitors.find(chain => chain.returnId === mixId));
  const target = $derived(mix?.returnId ?? '@master');
  const daw = $derived($hostState.product.daw);
  $effect(() => {
    const displayed = target;
    return () => stopFeedbackFinder(displayed);
  });
  const visibleParts = $derived(parts.filter(part => bank === 'All'
    || (bank === 'Inputs' && part.liveInput) || (bank === 'Parts' && !part.liveInput)));
  const visibleReturns = $derived(returns.filter(chain => bank === 'All'
    || (chain.outputPair > 0 ? bank === 'Monitor mixes' : bank === 'Buses and returns')));
  const showBuses = $derived(bank === 'All' || bank === 'Buses and returns');
  const showChannel = $derived(focused?.liveInput && visibleParts.includes(focused));

  // Every strip keeps the same room for its effects, so that the faders stay in line: as many as
  // the fullest strip has, up to four; more scroll inside their own box.
  const chains = $derived([...visibleParts, ...(showBuses ? buses : []), ...visibleReturns].map((strip) => strip.effects)
    .concat([mix ? mix.effects : $hostState.rack.masterEffects]));
  const effectRows = $derived(Math.min(4, Math.max(...chains.map((effects) => effects.length))) + 1);

  let dropTarget = $state('');
  function attachInsert(node, id) {
    const allowed = () => !$hostState.stageLocked && ['effect','insert'].includes($hostCanvasDrag.kind);
    function over(event) {
      if (!allowed()) return;
      event.preventDefault();
      event.dataTransfer.dropEffect = $hostCanvasDrag.kind === 'insert' && !event.ctrlKey ? 'move' : 'copy';
      dropTarget = id;
    }
    function leave(event) { if (!node.contains(event.relatedTarget)) dropTarget = ''; }
    function drop(event) {
      if (!allowed()) return;
      event.preventDefault();
      if ($hostCanvasDrag.kind === 'insert') transferChainBlock($hostCanvasDrag,id,event.ctrlKey);
      else addEffect(id,$hostCanvasDrag.id);
      dropTarget = '';
      hostCanvasDrag.set({kind:'',id:'',label:''});
    }
    node.addEventListener('dragover',over);
    node.addEventListener('dragleave',leave);
    node.addEventListener('drop',drop);
    return {update(value) {id = value;}, destroy() {
      node.removeEventListener('dragover',over);
      node.removeEventListener('dragleave',leave);
      node.removeEventListener('drop',drop);
    }};
  }

  function db(gain) {
    if (gain <= 0.001) return '-∞';
    const value = 20 * Math.log10(gain);
    return `${value >= 0 ? '+' : ''}${value.toFixed(1)}`;
  }

  const panText = (pan) => (Math.abs(pan) < 0.005 ? 'C' : `${pan < 0 ? 'L' : 'R'}${Math.round(Math.abs(pan) * 100)}`);

  function stripTitle(part) {
    return hostPartLabel(part, parts.findIndex(candidate => candidate.partId === part.partId));
  }
</script>

{#snippet groupSwitches(strip,id)}
  <div class="switches">
    {#each ['mute','solo'] as field}
      <button type="button" class="toggle" class:on={strip[field]} aria-pressed={!!strip[field]}
        aria-label={field+' '+strip.name} onclick={()=>setGroupSwitch(id,field,!strip[field])}>{field==='mute' ? 'M' : 'S'}</button>
    {/each}
  </div>
{/snippet}

{#snippet stripEffects(effects, name, chainId)}
  <div class="strip-effects" role="group" aria-label={`Effects on ${name}`} data-testid="strip-effects">
    <div class="effect-list">
      {#each effects as effect (effect.effectId)}
        {@const label = effect.pluginName || 'Effect'}
        <span class="effect" class:off={effect.bypassed} class:missing={effect.unresolved} data-testid="strip-effect">
          <button type="button" class="ctl light" role="switch" aria-checked={!effect.bypassed} aria-label={`${label} on`}
                  title={effect.bypassed ? 'Off: click to switch it on' : 'On: click to switch it off'}
                  onclick={() => setEffectBypassed(effect.effectId, !effect.bypassed)}><i></i></button>
          <button type="button" class="ctl name" title={`${label}${effect.unresolved ? ' (missing)' : ''}: show its settings`}
                  onclick={() => onOpenEffect(chainId, effect.effectId)}>{label}</button>
        </span>
      {/each}
    </div>
    <button type="button" class="ctl add" title={`Add an effect to ${name}`} aria-label={`Add an effect to ${name}`}
            disabled={$hostState.stageLocked} onclick={() => onOpenEffect(chainId, '@addEffect')}>{effects.length > 4 ? `+ (${effects.length} in all)` : effects.length ? '+' : '+ Effect'}</button>
  </div>
{/snippet}

{#snippet levelControl(id, label, accessibleLabel, value, change, parameterId = "@gain", meterId = id)}
  <div class="level-control">
    <ModulationTarget targetId={id} {parameterId} label={accessibleLabel} enabled={parts.some(part => part.partId === id)}>
    <div class="fader-slot">
      <input class="fader" aria-orientation="vertical" type="range" min="0" max="2" step="0.01" {value}
      aria-label={accessibleLabel} ondblclick={() => change(1)}
        oninput={(e) => change(Number(e.currentTarget.value))} />
    </div>
    </ModulationTarget>
    <HostStereoMeter id={meterId} {label} reading={$hostMeters.channels[meterId]} />
  </div>
  <span class="db">Gain {db(value)} dB</span>
  <span class="peak-reading" data-testid="mixer-peak">Peak {$hostMeters.channels[meterId]
    ? `${meterDbText($hostMeters.channels[meterId].maximumDb)} dBFS` : '—'}</span>
  <button type="button" class="toggle" class:on={$hostState.product.daw.listenStrips.includes(id)}
    aria-label={'Listen to '+label} aria-pressed={$hostState.product.daw.listenStrips.includes(id)}
    onclick={()=>listenStrip(id)}>Listen</button>
{/snippet}

<div class="mixer" data-testid="host-mixer" style={`--mixer-upper-height:${40 + returns.length * 30}px;--mixer-effects-height:${effectRows * 28}px`}>
  <div class="mixer-heading"><h2>Mixer</h2><span>OUTPUT · dBFS</span>
    <label>Bank <select bind:value={bank}>
      {#each ['All','Inputs','Parts','Buses and returns','Monitor mixes'] as name}<option>{name}</option>{/each}
    </select></label>
    <label>Faders show <select value={mix?.returnId ?? ''} onchange={e => mixId = e.currentTarget.value}>
      <option value="">Main</option>
      {#each monitors as chain (chain.returnId)}<option value={chain.returnId}>{chain.name}</option>{/each}
    </select></label>
    {#if monitors.length}<DeskTalkbackButton mixId={mix?.returnId ?? ''} owner="mixer" />{/if}
    <button type="button" class="ghost" aria-expanded={daw.feedbackTarget === target}
      onclick={() => daw.feedbackTarget === target ? stopFeedbackFinder(target) : startFeedbackFinder(target)}>Feedback finder</button>
    <button type="button" class="ghost" data-testid="mixer-clear-peaks"  onclick={() => resetHostMeterPeaks()}>Clear peaks</button>
  </div>
  {#if daw.feedbackTarget === target}
    <section class="finder" aria-label="Feedback finder">
      <strong>{mix?.name ?? 'Main'}</strong>
      <span>{daw.feedbackHz ? `Sustained ring · ${daw.feedbackHz} Hz` : 'Listening for a sustained ring…'}</span>
      {#if daw.feedbackNotchHz}<span>Active notch · {daw.feedbackNotchHz} Hz</span>{/if}
      <button class="ghost" disabled={!daw.feedbackHz || daw.feedbackHz === daw.feedbackNotchHz}
        onclick={() => applyFeedbackNotch(target,daw.feedbackHz)}>{daw.feedbackNotchHz ? 'Replace notch' : 'Apply notch'}</button>
      {#if daw.feedbackNotchHz}<button class="ghost" onclick={() => clearFeedbackNotch(target)}>Remove notch</button>{/if}
      <button class="ghost" onclick={() => stopFeedbackFinder(target)}>Close</button>
    </section>
  {/if}
  <ModulationSources />
  <div class="desk" class:with-channel={showChannel}>
  <div class="strips">
    {#each visibleParts as part (part.partId)}
      {@const index = parts.indexOf(part)}
      {@const pan = mix ? part.sends.find(s=>s.returnId===mix.returnId)?.pan ?? 0 : part.pan}
      <div class="strip" use:attachInsert={part.partId} class:drop-target={!!$hostCanvasDrag.kind && dropTarget === part.partId} class:focused={part.partId === $hostState.rack.focusedPartId}
           class:disabled={!part.enabled} data-testid="mixer-part-strip" data-part-id={part.partId}>
        <button type="button" class="strip-name part-strip-name" title={stripTitle(part)} aria-label={`Select ${stripTitle(part)}`}
                aria-pressed={part.partId === $hostState.rack.focusedPartId}
                onclick={() => focusRackPart(part.partId, { followEditor: false })}>
          <HostPartIdentity {part} {index} stacked />
        </button>
        {#if part.liveInput}
          <span class="strip-kind">{part.audioReturnChannel >= 0 ? 'IN ' + (part.audioReturnChannel + 1) + (part.audioReturnStereo ? '–' + (part.audioReturnChannel + 2) : '') : 'Input unassigned'}</span>
          {#if part.channelStrip}
            <div class="sections" aria-label="Input processing">
              {#each [['HP','highPass'],['G','gate'],['EQ','equalizer'],['C','compressor']] as section}
                <span class:engaged={part.channelStrip[section[1]]}>{section[0]}</span>
              {/each}
            </div>
            <span class="strip-kind">GR {($hostMeters.channels['@input:' + part.partId]?.reductionDb ?? 0).toFixed(1)} dB</span>
          {/if}
          {#if $hostAudioDevices.roundTripMs >= 0}
            <span>Round trip + inserts · {($hostAudioDevices.roundTripMs + part.latencyMs).toFixed(1)} ms</span>
          {:else}
            <span>Insert latency · {part.latencyMs.toFixed(1)} ms</span>
          {/if}
          <HostStereoMeter id={'@input:' + part.partId} label="Input before inserts" clipLabel="CLIP"
            reading={$hostMeters.channels['@input:' + part.partId]} />
        {/if}
        {@render stripEffects(part.effects, stripTitle(part), part.partId)}
        <div class="strip-upper">
        <ModulationTarget targetId={part.partId} parameterId="@pan" label="Pan" enabled={!mix}>
        <span class="pan">
          <Knob value={pan} min={-1} max={1} reset={0} size={34} label={`Pan — ${stripTitle(part)}${mix ? " to "+mix.name : ""}`}
                format={panText} testid="mixer-pan" onchange={v => mix ? setMonitorPan(part.partId,mix.returnId,v) : setPartMixer(part.partId,{pan:v})} />
          <small>{panText(pan)}</small>
        </span>
        </ModulationTarget>
        {#if returns.length > 0}
          <!-- One send row per RETURN, whether the part sends there yet or not: moving a
               silent row's slider creates the send natively (setSendLevel is create-or-
               update), which is exactly how a desk's aux knobs behave at zero. -->
          <div class="sends">
            {#each returns as chain (chain.returnId)}
              {@const pre = !!part.sends.find(s => s.returnId === chain.returnId)?.preFader}
              <ModulationTarget targetId={part.partId} parameterId={'@send:' + chain.returnId} label={chain.name}>
              <span class="send" title={`Send to ${chain.name}`}>
                <Knob value={part.sends.find((s) => s.returnId === chain.returnId)?.level ?? 0} min={0} max={2} reset={0}
                      size={26} label={`Send to ${chain.name} — ${stripTitle(part)}`} testid="mixer-send"
                      format={(v) => `${db(v)} dB`} onchange={(v) => setSendLevel(part.partId, chain.returnId, v)} />
                <span>{chain.name.slice(0, 6)}</span>
                <button type="button" aria-label={'Pre-fader send to '+chain.name} aria-pressed={pre}
                  onclick={()=>setPreFaderSend(part.partId,chain.returnId,!pre)}>{pre?'Pre':'Post'}</button>
              </span>
              </ModulationTarget>
            {/each}
          </div>
        {/if}
        </div>
        {#if mix}
          {@const destination = mix.returnId}
          {@render levelControl(part.partId, stripTitle(part), `Send to ${mix.name} — ${stripTitle(part)}`,
            part.sends.find(s => s.returnId === destination)?.level ?? 0,
            level => setMonitorSend(part.partId, destination, level), '@send:' + destination, '@send:' + part.partId + '/' + destination)}
        {:else}
        {@render levelControl(part.partId, stripTitle(part), `Volume — ${stripTitle(part)}`, part.volume,
          (volume) => setPartMixer(part.partId, { volume }))}
        {/if}
        <div class="switches">
          <button type="button" class="toggle" class:on={part.mute} title="Mute"
                  onclick={() => setPartMixer(part.partId, { mute: !part.mute })}>M</button>
          <button type="button" class="toggle" class:on={part.solo} title="Solo"
                  onclick={() => setPartMixer(part.partId, { solo: !part.solo })}>S</button>
          <button type="button" class="toggle" class:on={part.enabled} title="Part enabled"
                  onclick={() => setPartMixer(part.partId, { enabled: !part.enabled })}>On</button>
        </div>
        {#if buses.length > 0}
          <!-- Where this part goes. A bus is a destination, not a copy: routed here, the
               part reaches the master through the bus and its inserts. -->
          <select class="out" title="Destination" value={part.destinationBusId}
                  data-testid="strip-destination"
                  onchange={(e) => setPartDestination(part.partId, e.currentTarget.value)}>
            <option value="">Master</option>
            {#each buses as bus (bus.busId)}
              <option value={bus.busId}>{bus.name}</option>
            {/each}
          </select>
        {/if}
        {#if (outputPairs > 1 || part.outputPair >= outputPairs) && !part.hardware}
          <select class="out" title="Output pair" value={part.outputPair}
                  onchange={(e) => setPartOutputPair(part.partId, Number(e.currentTarget.value))}>
            {#if part.outputPair >= outputPairs}<option value={part.outputPair} disabled>Not mapped · Out {2*part.outputPair+1}/{2*part.outputPair+2}</option>{/if}
            {#each Array.from({ length: outputPairs }, (_, i) => i) as pair}
              <option value={pair}>{pair === 0 ? 'Main' : `Out ${pair + 1}`}</option>
            {/each}
          </select>
        {/if}
      </div>
    {/each}

    {#each (showBuses ? buses : []) as bus (bus.busId)}
      <div class="strip bus" use:attachInsert={bus.busId} class:drop-target={!!$hostCanvasDrag.kind && dropTarget === bus.busId} data-testid="bus-strip">
        <div class="strip-header">
        <input type="text" class="strip-name editable-name" value={bus.name}
               aria-label="Bus name" title="Rename group bus"
               onchange={(e) => renameBus(bus.busId, e.currentTarget.value)} />
        <span class="strip-kind">
          bus
          {#if bus.latencyMs > 0.05}<br />+{bus.latencyMs.toFixed(1)} ms{/if}
        </span>
        </div>
        {@render stripEffects(bus.effects, bus.name, bus.busId)}
        <div class="strip-upper"></div>
        {@render levelControl(bus.busId, `Bus · ${bus.name}`, `Bus level — ${bus.name}`, bus.level,
          (level) => setBusLevel(bus.busId, level))}
        {@render groupSwitches(bus,bus.busId)}
        <!-- A bus can feed another bus; a routing that would close a loop is refused natively
             and is not offered here either. Excluding only the bus ITSELF was not enough — an
             indirect loop (A into B, then B into A) was still on the menu, and picking it got
             you an error instead of a destination. -->
        <select class="out" title="Destination" value={bus.destinationBusId}
                onchange={(e) => setBusDestination(bus.busId, e.currentTarget.value)}>
          <option value="">Master</option>
          {#each buses.filter((other) => !busDestinationWouldLoop($hostState.rack, bus.busId, other.busId)) as other (other.busId)}
            <option value={other.busId}>{other.name}</option>
          {/each}
        </select>
        <HostConfirmButton identity={JSON.stringify([bus.busId])} aria-label="Remove bus" type="button" class="ghost danger" title="Remove this bus (its parts go back to the master)"
                onclick={() => removeBus(bus.busId)}>×</HostConfirmButton>
      </div>
    {/each}

    {#each visibleReturns as chain (chain.returnId)}
      <div class="strip return" use:attachInsert={chain.returnId} class:drop-target={!!$hostCanvasDrag.kind && dropTarget === chain.returnId}>
        <div class="strip-header">
        <span class="strip-name" title={`Return — ${chain.name}`}>{chain.name}</span>
        <span class="strip-kind">return</span>
        </div>
        {@render stripEffects(chain.effects, chain.name, chain.returnId)}
        <div class="strip-upper">
          {#if outputPairs > 1 || chain.outputPair > 0}
            <select aria-label={'Output for '+chain.name} value={chain.outputPair || 0}
              onchange={e=>setReturnOutput(chain.returnId,Number(e.currentTarget.value))}>
              <option value={0}>Main</option>
              {#each Array.from({length:outputPairs-1},(_,i)=>i+1) as pair}
                <option value={pair}>Out {pair*2+1}/{pair*2+2}</option>
              {/each}
              {#if chain.outputPair >= outputPairs}<option value={chain.outputPair}>Output unavailable</option>{/if}
            </select>
          {/if}
        </div>
        {@render levelControl(chain.returnId, `Return · ${chain.name}`, `Return level — ${chain.name}`, chain.level,
          (level) => setReturnLevel(chain.returnId, level))}
        {@render groupSwitches(chain,chain.returnId)}
      </div>
    {/each}

    <div class="strip master" use:attachInsert={mix?.returnId ?? 'master'}
         class:drop-target={!!$hostCanvasDrag.kind && dropTarget === (mix?.returnId ?? 'master')}>
      <div class="strip-header">
      <span class="strip-name">{mix?.name ?? 'Master'}</span>
      <span class="strip-kind">{$hostState.rack.masterLatencyMs.toFixed(1)} ms</span>
      </div>
      {@render stripEffects(mix ? mix.effects : $hostState.rack.masterEffects, mix?.name ?? 'Master', mix?.returnId ?? 'master')}
      <div class="strip-upper"><span class="strip-kind">Output {(mix?.outputPair ?? 0)*2+1}–{(mix?.outputPair ?? 0)*2+2}</span></div>
      {#if mix}
        {@const destination = mix.returnId}
        {@render levelControl(destination, mix.name, 'Monitor master — ' + mix.name, mix.level,
          level => setReturnLevel(destination, level))}
      {:else}
      {@render levelControl('@master', 'Master', 'Master level', $hostState.product.daw.masterLevel,
        (level) => setMasterLevel(level))}
      {/if}
      <span class="engine" class:hot={$hostState.audio.cpu > 0.8}>
        {Math.round($hostState.audio.cpu * 100)}% CPU{$hostState.audio.xruns > 0 ? ` · ${$hostState.audio.xruns} xruns` : ''}
      </span>
    </div>

    {#if showBuses}
    <div class="strip add-bus">
      <button type="button" class="ghost" title="Group several instruments into one bus with its own effects"
              data-testid="mixer-add-bus" onclick={() => addBus()}>+ Bus</button>
    </div>

    {/if}
    {#if parts.length === 0 && bank === "All"}
      <div class="empty-hint">Nothing to mix yet — add parts in the rack above.</div>
    {/if}
  </div>
  {#if showChannel && focused.channelStrip}
    <DeskChannelStrip part={focused} label={stripTitle(focused)} />
  {/if}
  </div>
</div>

<style>
  .finder { display:flex; align-items:center; flex-wrap:wrap; gap:0.65rem; padding:0.5rem; }
  .desk { min-width:0; }
  .desk.with-channel { display:grid; grid-template-columns:minmax(0,1fr) minmax(14rem,18rem); gap:.6rem; }
  @media(max-width:760px) { .desk.with-channel { grid-template-columns:minmax(0,1fr); } }
  .strip.drop-target { outline:2px solid var(--skin-primary, #78badb); }
  :global(.host-workspace.host-workspace) .mixer button.part-strip-name { width: 90px; max-width: 90px; height: 76px; flex: none; padding: 6px; white-space: normal; }
  .mixer { --mixer-meter-height: 180px; min-width: 0; background: var(--host-bg-deep); border: 1px solid var(--host-line-soft); border-radius: var(--host-radius-panel); padding: 10px; }
  .mixer-heading { display: flex; gap: 10px; align-items: center; flex-wrap: wrap; margin-bottom: 12px; }
  .mixer-heading h2 { margin: 0; font-size: 16px; }
  .mixer-heading > span { font-size: 10px; letter-spacing: .06em; color: var(--host-text-soft); }
  .mixer-heading > button { margin-left: auto; }
  .sections { display:flex; gap:4px; font-size:10px; color:var(--host-text-soft); }
  .sections .engaged { color:var(--host-accent, #78badb); font-weight:bold; }
  .strips { display: flex; gap: 5px; overflow-x: auto; align-items: stretch; }
  .strip { display: flex; flex-direction: column; align-items: center; gap: 8px;
           background: var(--host-surface); border: 1px solid var(--host-line-soft); border-radius: var(--host-radius-panel);
           padding: 10px 8px; min-width: 98px; flex: none; }
  .strip-header { height: 76px; display: flex; flex-direction: column; align-items: center; justify-content: center; gap: 6px; flex: none; }
  .strip-upper { height: var(--mixer-upper-height); display: flex; flex-direction: column; align-items: center; gap: 4px; width: 100%; flex: none; }
  .strip-effects { height: var(--mixer-effects-height); width: 116px; flex: none; display: flex; flex-direction: column; gap: 3px; }
  .effect-list { flex: 0 1 auto; min-height: 0; overflow-y: auto; display: flex; flex-direction: column; gap: 3px; }
  .effect-list:empty { display: none; }
  .strip-effects .ctl { margin: 0; padding: 0; min-width: 0; min-height: 0; border: 0; background: none; color: inherit; font: inherit; font-size: 12px; cursor: pointer; }
  .effect { flex: none; height: 25px; box-sizing: border-box; display: flex; border: 1px solid var(--host-line, #35404a); border-radius: 4px; background: var(--host-surface-raised, #202830); }
  .effect:hover { border-color: var(--host-accent-strong, #79b9ee); }
  .strip-effects .light { flex: none; width: 22px; display: grid; place-items: center; }
  .light i { width: 9px; height: 9px; box-sizing: border-box; border-radius: 50%; border: 2px solid var(--host-text-faint, #65717c); }
  .light[aria-checked='true'] i { border: 0; background: var(--host-active, #58a879); }
  .strip-effects .name { flex: 1; padding-right: 5px; text-align: left; overflow: hidden; text-overflow: ellipsis; white-space: nowrap; }
  .effect.off { border-style: dashed; background: none; color: var(--host-text-soft, #8d9aa5); }
  .effect.missing { border-color: var(--host-danger-line, #7a4a4a); color: var(--host-danger, #e8b5b5); }
  .strip-effects .add { flex: none; height: 25px; box-sizing: border-box; border: 1px dashed var(--host-line-strong, #56626e); border-radius: 4px; color: var(--host-text-soft, #aab5be); }
  .strip-effects .add:hover:enabled { border-color: var(--host-accent-strong, #79b9ee); color: var(--host-accent-strong, #79b9ee); }
  .strip-effects .ctl:focus-visible { outline: 2px solid var(--host-accent-strong, #79b9ee); outline-offset: -2px; }
  .level-control { display: flex; align-items: stretch; justify-content: center; gap: 12px; margin-top: 24px; }
  .peak-reading { font-size: 11px; color: var(--host-text-soft); font-variant-numeric: tabular-nums; }
  .strip.focused { border-color: var(--skin-primary, #67abe3); box-shadow: inset 0 0 0 1px var(--skin-primary, #3d81c4); }
  .strip.disabled { opacity: 0.68; }
  .strip.return { background: var(--host-active-surface, #142020); }
  .strip.master { background: var(--host-pending-surface, #1d1a14); border-color: var(--host-line, #3a3223); }
  .strip.bus { background: var(--host-accent-surface, #171d2a); border-color: var(--host-line, #29344a); }
  .strip.add-bus { justify-content: center; min-width: 76px; background: none; border-style: dashed; }
  .ghost { background: none; border: 1px solid var(--host-line-soft); border-radius: var(--host-radius-control); color: var(--host-text-soft);
           cursor: pointer; font-size: 12px; padding: 3px 7px; }
  .mixer :global(.ghost.danger) { color: var(--host-danger); }
  .strip-name { max-width: 92px; overflow: hidden; text-overflow: ellipsis; white-space: nowrap;
                font-size: 12px; font-weight: 600; color: var(--skin-text, #e2e8ed); background: none; border: none;
                cursor: pointer; padding: 2px 4px; }
  span.strip-name { cursor: default; }
  input.strip-name { width: 92px; box-sizing: border-box; text-align: center; }
  .strip-kind { font-size: 11px; color: var(--skin-dim, #8d9aa5); }
  .pan { display: flex; align-items: center; gap: 6px; font-size: 11px; color: var(--skin-label, #96a2ad); font-variant-numeric: tabular-nums; }
  .pan small { min-width: 26px; }
  .sends { display: flex; flex-direction: column; gap: 4px; width: 100%; }
  .send { display: flex; height: 28px; align-items: center; gap: 6px; font-size: 11px; color: var(--skin-label, #96a2ad); }
  /* Rotate a horizontal range so WebKitGTK and WebView2 use the same thumb travel
     and pointer hit area. Increasing the value moves the cap upwards. */
  .fader-slot { position: relative; width: 26px; height: var(--mixer-meter-height); }
  .fader-slot .fader {
    position: absolute; left: 50%; top: 50%; width: var(--mixer-meter-height); height: 26px;
    margin: 0; direction: ltr; transform: translate(-50%, -50%) rotate(-90deg);
  }
  .db { font-size: 12px; color: var(--skin-label, #b1bbc3); font-variant-numeric: tabular-nums; }
  .switches { display: flex; gap: 4px; }
  .switches .toggle { min-width: 30px; font-size: 11px; padding: 3px 7px; background: var(--host-surface-raised); color: var(--host-text-soft);
                      border: 1px solid var(--host-line-soft); border-radius: var(--host-radius-control); cursor: pointer; }
  .switches .toggle.on { background: var(--host-accent-surface); color: var(--host-text); border-color: var(--host-accent); }
  .out { font-size: 11px; background: var(--host-field); color: var(--host-text); border: 1px solid var(--host-line-soft);
         border-radius: var(--host-radius-control); }
  .engine { font-size: 11px; color: var(--skin-label, #96a2ad); }
  .engine.hot { color: var(--skin-warn, #e0a056); }
  .empty-hint { color: var(--skin-dim, #66707b); font-size: 12px; align-self: center; padding: 20px; }
</style>
