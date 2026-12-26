<script>
  import { applyControlPatch, getSection, updateControlProperty } from '../stores/controls.js';
  import { selectedComponentIds } from '../stores/panels.js';
  import { getBindableComponentPorts } from '../models/componentPorts.js';
  import PropertyCell from '../properties/PropertyCell.svelte';
  import PropertySection from '../properties/PropertySection.svelte';
  import PropertyToggle from '../properties/PropertyToggle.svelte';
  import { DEFAULT_DEVICE_ROLE } from '../stores/deviceConstants.js';
  import Plug from 'lucide-svelte/icons/plug';
  import Link2 from 'lucide-svelte/icons/link-2';
  import Music from 'lucide-svelte/icons/music';
  import { patternEditingChoice, patternEditingPatch } from '../utils/arpPatternLayouts.js';
  import { MIDI_CONTROL_KIND, MIDI_CONTROL_MESSAGES, midiControlBindingFrom, midiControlLabel, isMidiControlBinding, canSendMidiControl } from '../utils/midiControlBindings.js';
  import { deviceRoleMappings, midiDestinations, latestMidiInputMessage } from '../stores/deviceProfiles.js';
  import { previewModeEnabled } from '../stores/interactionPreview.js';
  import { displayTabRequest } from '../stores/displayTab.js';
  import { parseMidiHex } from '../utils/midiNoteInput.js';
  import { OSC_CONTROL_KIND, oscControlBinding } from '../utils/oscControlBindings.js';
  import { oscLearnNext } from '../scripting/panelRuntime.js';
  import { repliesCanArrive, SIMULATED_DEVICE } from '../utils/midiEndpoints.js';
  import { PRODUCT_NAME } from '../product.js';

  let { control = null } = $props();

  let core = $derived(getSection(control, 'Core'));
  let deviceBindings = $derived(getSection(control, 'DeviceBindings'));
  let multiEdit = $derived($selectedComponentIds.size > 1);
  let ports = $derived(getBindableComponentPorts(control));
  let bindings = $derived(Array.isArray(deviceBindings?.bindings) ? deviceBindings.bindings : []);

  let selectedIndex = $state(0);

  // An arpeggiator grid edits a synth's user pattern only when it is marked for that synth's
  // layout. The mark used to be settable by a generator alone; this is where an author sets it.
  let patternChoice = $derived(patternEditingChoice(control));
  let patternStatus = $derived.by(() => {
    if (!patternChoice) return '';
    if (!patternChoice.kind) return 'Not a synth\'s pattern: the grid plays and edits on its own.';
    if (patternChoice.deviceRole) return `Loop End Step is bound to ${patternChoice.endStep} on ${patternChoice.deviceRole}: Read Pattern and Send Pattern talk to it.`;
    return `Bind the Loop End Step port to ${patternChoice.endStep} (Add, then Port: Loop End Step). Its device is the one Read Pattern and Send Pattern talk to.`;
  });

  let selectedBinding = $derived(bindings[selectedIndex] ?? null);
  let bindingRole = $derived(selectedBinding?.deviceRole || DEFAULT_DEVICE_ROLE);
  let roleMapping = $derived($deviceRoleMappings?.[bindingRole]);
  let bindingStatus = $derived.by(() => {
    if (deviceBindings?.enabled === false) return 'Bindings are disabled. Enable them above.';
    if (!selectedBinding) return 'Add a binding, or drag a parameter from Device or a learned control from MIDI onto this component.';
    if (!ports.some((port) => port.id === selectedBinding.port)) return 'Choose a value port exposed by this component.';
    if (!roleMapping?.profileId) return `No profile is mapped to ${bindingRole}. Configure it in Settings → MIDI.`;
    if (selectedBinding.kind === OSC_CONTROL_KIND) {
      if (!String(selectedBinding.address ?? '').startsWith('/')) return 'Press Learn and move the control on the tablet, or type its OSC address.';
      return `Follows ${selectedBinding.address} on the panel's OSC port${selectedBinding.sendBack === false ? '' : ', and sends its value back'}.`;
    }
    if (selectedBinding.kind === MIDI_CONTROL_KIND) {
      if (!isMidiControlBinding(selectedBinding)) return 'Choose a valid MIDI message and controller number.';
      if (!canSendMidiControl(selectedBinding)) return 'This message is input only. Move the hardware control to update it.';
    } else {
      if (!selectedBinding.parameterId?.trim()) return 'Choose a parameter from Device, or enter its profile ID below.';
    }
    if (selectedBinding.dryRun !== false) return 'Dry Run is on. Turn it off below to send MIDI.';
    const destination = roleMapping?.midiDestination;
    if (!destination || destination.type === 'previewOnly') return 'Output is Preview Only. Choose a MIDI output in Ports or Settings → MIDI.';
    if (destination.type === 'none') return 'MIDI output is disabled. Choose an output in Ports or Settings → MIDI.';
    if (!$midiDestinations.some((port) => port.id === destination.id)) return 'The selected MIDI output is unavailable. Reconnect it or choose another port.';
    if (!$previewModeEnabled) return 'Edit mode. Turn on Preview in the left rail to operate this control.';
    return `Ready to send to ${destination.name || destination.id}. Check MIDI for outgoing messages.`;
  });

  let lastReceived = $state('');
  $effect(() => {
    // A keep-alive/clock must not immediately replace the controller the user just moved.
    lastReceived = '';
    const role = bindingRole;
    return latestMidiInputMessage.subscribe((message) => {
      if (message?.deviceRole && message.deviceRole !== role) return;
      const [status, first, second] = parseMidiHex(message?.hex);
      if (!(status >= 0x80 && status < 0xf0)) return;
      const channel = (status & 15) + 1;
      const kind = status & 0xf0;
      lastReceived = kind === 0xb0 ? `CC ${first} · ch ${channel} · value ${second}`
        : kind === 0x90 || kind === 0x80 ? `Note ${first} · ch ${channel} · velocity ${second}`
        : `Ch ${channel} · ${message.hex}`;
    });
  });
  let inputStatus = $derived(!repliesCanArrive(roleMapping)
    ? 'No MIDI input selected. Choose an input in Ports or Settings → MIDI.'
    : lastReceived || (roleMapping?.midiDestination?.type === SIMULATED_DEVICE
      ? 'The simulated device answers requests on its own. It does not send anything unasked.'
      : 'Waiting for MIDI. Move a control on the instrument.'));

  $effect(() => {
    if (selectedIndex >= bindings.length) selectedIndex = Math.max(0, bindings.length - 1);
  });

  function writeBindings(nextBindings) {
    if (!core?.id) return;
    if (deviceBindings) {
      updateControlProperty(core.id, 'DeviceBindings.bindings', nextBindings);
    } else {
      updateControlProperty(core.id, 'DeviceBindings', {
        _type: 'DeviceBindings',
        enabled: true,
        debug: false,
        bindings: nextBindings,
      });
    }
  }

  function setEnabled(value) {
    if (!core?.id) return;
    if (deviceBindings) {
      updateControlProperty(core.id, 'DeviceBindings.enabled', value);
    } else {
      updateControlProperty(core.id, 'DeviceBindings', {
        _type: 'DeviceBindings',
        enabled: value,
        debug: false,
        bindings: [],
      });
    }
  }

  function addBinding() {
    const port = ports[0]?.id ?? 'value';
    const next = [
      ...bindings,
      {
        kind: 'deviceParameter',
        port,
        deviceRole: DEFAULT_DEVICE_ROLE,
        parameterId: '',
        parameterType: '',
        adoptMetadata: true,
        dryRun: true,
        feedback: {
          receiveUpdates: true,
          ignoreOwnEchoes: true,
          echoWindowMs: 250,
        },
      },
    ];
    writeBindings(next);
    selectedIndex = next.length - 1;
  }

  function removeBinding() {
    if (!selectedBinding) return;
    writeBindings(bindings.filter((_, index) => index !== selectedIndex));
  }

  let isMidiControl = $derived(selectedBinding?.kind === MIDI_CONTROL_KIND);
  let isOscControl = $derived(selectedBinding?.kind === OSC_CONTROL_KIND);
  let oscLearning = $state(false);

  // OSC learn: the next message that arrives on the panel's port names the address.
  function learnOsc() {
    const index = selectedIndex;
    oscLearning = oscLearnNext((address) => {
      oscLearning = false;
      writeBindings(bindings.map((binding, i) => (i === index ? { ...binding, address } : binding)));
    });
  }

  /** What a binding is, in one phrase, for the picker. */
  function bindingSummary(binding) {
    if (binding?.kind === MIDI_CONTROL_KIND) return midiControlLabel(binding) || 'CC ?';
    if (binding?.kind === OSC_CONTROL_KIND) return binding.address || 'OSC ?';
    return binding?.parameterId || 'unassigned';
  }

  // Same reason as setBindingKind: a binding left carrying a controller number after switching to
  // aftertouch reads as though the number still means something.
  function setBindingMessage(message) {
    if (!selectedBinding) return;
    const next = midiControlBindingFrom({
      message,
      controller: selectedBinding.controller ?? 0,
      parameterMsb: selectedBinding.parameterMsb ?? 0,
      parameterLsb: selectedBinding.parameterLsb ?? 0,
      valueResolution: selectedBinding.valueResolution ?? 7,
      port: selectedBinding.port ?? 'value',
      deviceRole: selectedBinding.deviceRole ?? DEFAULT_DEVICE_ROLE,
    });
    if (!next) return;
    writeBindings(bindings.map((binding, index) => (index === selectedIndex
      ? { ...next, channel: selectedBinding.channel ?? 0, dryRun: selectedBinding.dryRun !== false }
      : binding)));
  }

  // Switching kind rewrites the binding rather than leaving both sets of fields on it: a binding
  // carrying a parameterId AND a controller reads as though it does both, and it does not.
  function setBindingKind(kind) {
    if (!selectedBinding) return;
    const port = selectedBinding.port ?? 'value';
    const deviceRole = selectedBinding.deviceRole ?? DEFAULT_DEVICE_ROLE;
    const next = kind === OSC_CONTROL_KIND ? oscControlBinding(port)
      : kind === MIDI_CONTROL_KIND
      ? midiControlBindingFrom({ controller: selectedBinding.controller ?? 0, port, deviceRole })
      : {
        kind: 'deviceParameter', port, deviceRole,
        parameterId: '', parameterType: '', adoptMetadata: true, dryRun: true,
        feedback: { receiveUpdates: true, ignoreOwnEchoes: true, echoWindowMs: 250 },
      };
    if (!next) return;
    writeBindings(bindings.map((binding, index) => (index === selectedIndex ? next : binding)));
  }

  function setBindingProp(prop, value) {
    if (!selectedBinding) return;
    const next = bindings.map((binding, index) =>
      index === selectedIndex ? { ...binding, [prop]: value } : binding
    );
    writeBindings(next);
  }

  function setFeedbackProp(prop, value) {
    if (!selectedBinding) return;
    const next = bindings.map((binding, index) =>
      index === selectedIndex
        ? { ...binding, feedback: { ...(binding.feedback ?? {}), [prop]: value } }
        : binding
    );
    writeBindings(next);
  }
</script>

{#if multiEdit}
  <div class="placeholder">Device binding editing is single-selection only right now.</div>
{:else}
  <PropertySection title="Device Bindings" icon={Plug}>
    <PropertyCell label="Enabled" span={1} hint="Enable MIDI and device parameter bindings for this component.">
      <PropertyToggle value={deviceBindings?.enabled !== false} onchange={() => setEnabled(!(deviceBindings?.enabled !== false))} />
    </PropertyCell>
    <PropertyCell label="Add" span={1} hint="Add a binding, then choose a device parameter or MIDI message.">
      <button class="action-btn" data-tour="binding-add" onclick={addBinding}>Add</button>
    </PropertyCell>
    <PropertyCell label="Remove" span={1} hint="Remove the selected semantic parameter binding.">
      <button class="action-btn danger" onclick={removeBinding} disabled={!selectedBinding}>Remove</button>
    </PropertyCell>
    <PropertyCell label="Ports" span={1} hint="Value ports exposed by this component type.">
      <div class="port-list">{ports.map((port) => port.id).join(', ') || 'None'}</div>
    </PropertyCell>
    <PropertyCell label="Binding status" span={4} hint="The next step needed to operate this binding.">
      <div class="binding-status" role="status">{bindingStatus}</div>
    </PropertyCell>
    <PropertyCell label="Last received" span={4} hint="The last MIDI control received for this device role; clock and keep-alive messages are ignored.">
      <div class="binding-status">{inputStatus}</div>
      <div class="binding-links">
        <button onclick={() => displayTabRequest.set({ tab: 'ports' })}>Configure ports</button>
        <button onclick={() => displayTabRequest.set({ tab: 'midi' })}>MIDI learn</button>
      </div>
    </PropertyCell>
  </PropertySection>

  {#if patternChoice}
    <PropertySection title="Arpeggio Pattern" icon={Music}>
      <PropertyCell label="Synth" span={2} hint="Whose user arpeggio pattern this grid reads and sends. Read Pattern, Send Pattern and the readback status use that synth's parameters and requests. A per-copy setting: it does not change the library component.">
        <select class="val" value={patternChoice.kind} onchange={(e) => applyControlPatch(core.id, patternEditingPatch(e.target.value))}>
          {#each patternChoice.options as option (option.kind)}
            <option value={option.kind}>{option.label}</option>
          {/each}
        </select>
      </PropertyCell>
      <PropertyCell label="Device" span={2} hint="Which device the pattern is read from and sent to.">
        <div class="binding-status" role="status">{patternStatus}</div>
      </PropertyCell>
    </PropertySection>
  {/if}

  {#if bindings.length > 0}
    <PropertySection title="Selected Binding" icon={Link2}>
      <PropertyCell label="Binding" span={2} hint="Select which semantic binding to edit.">
        <select class="val" value={selectedIndex} onchange={(e) => selectedIndex = Number(e.target.value)}>
          {#each bindings as binding, index}
            <option value={index}>{binding.port || 'port'} -> {bindingSummary(binding)}</option>
          {/each}
        </select>
      </PropertyCell>
      <PropertyCell label="Port" span={2} hint="Component value port that drives this binding.">
        <select class="val" value={selectedBinding?.port ?? ''} onchange={(e) => setBindingProp('port', e.target.value)}>
          {#each ports as port}
            <option value={port.id}>{port.label ?? port.id}</option>
          {/each}
        </select>
      </PropertyCell>
      <PropertyCell label="Role" span={2} hint="Logical device role used by the panel.">
        <input class="val" value={selectedBinding?.deviceRole || DEFAULT_DEVICE_ROLE} onchange={(e) => setBindingProp('deviceRole', e.target.value)} />
      </PropertyCell>
      <PropertyCell label="Kind" span={2} hint="A profile parameter is compiled by the device engine; a MIDI control is sent as raw bytes and matched on arrival.">
        <select class="val" data-tour="binding-kind" value={selectedBinding?.kind ?? 'deviceParameter'} onchange={(e) => setBindingKind(e.target.value)}>
          <option value="deviceParameter">Device parameter</option>
          <option value="midiControl">MIDI control (raw CC)</option>
          <option value="oscControl">OSC address</option>
        </select>
      </PropertyCell>
      {#if isOscControl}
        <PropertyCell label="Address" span={3} hint="The OSC address that moves this control, such as /fader/1. Learn takes the next message that arrives on the panel's OSC port; OSC wildcards are allowed.">
          <input class="val" value={selectedBinding?.address ?? ''} placeholder="/fader/1" onchange={(e) => setBindingProp('address', e.target.value.trim())} />
        </PropertyCell>
        <PropertyCell label="Learn" span={1} hint="Wait for the next OSC message and take its address. Move the control on the tablet.">
          <button class="action-btn" onclick={learnOsc}>{oscLearning ? 'Waiting…' : 'Learn'}</button>
        </PropertyCell>
        <PropertyCell label="Value" span={1} hint="Which of the message's values to use, for a message that carries several (an XY pad sends two). 1 is the first.">
          <input class="val" type="number" min="1" value={selectedBinding?.valueIndex ?? 1} onchange={(e) => setBindingProp('valueIndex', Math.max(1, Math.round(Number(e.target.value) || 1)))} />
        </PropertyCell>
        <PropertyCell label="From" span={1} hint="The lowest value the sender sends. TouchOSC sends 0 to 1.">
          <input class="val" type="number" value={selectedBinding?.min ?? 0} onchange={(e) => setBindingProp('min', Number(e.target.value) || 0)} />
        </PropertyCell>
        <PropertyCell label="To" span={1} hint="The highest value the sender sends. It is scaled to this control's own range.">
          <input class="val" type="number" value={selectedBinding?.max ?? 1} onchange={(e) => setBindingProp('max', Number.isFinite(Number(e.target.value)) ? Number(e.target.value) : 1)} />
        </PropertyCell>
        <PropertyCell label="Send back" span={1} hint="When this control moves for any other reason (a hand, a dump, the DAW), send its value to the address, so the tablet follows. Never for a move that came from that address.">
          <PropertyToggle value={selectedBinding?.sendBack !== false} onchange={() => setBindingProp('sendBack', !(selectedBinding?.sendBack !== false))} />
        </PropertyCell>
        <PropertyCell label="Send to" span={2} hint="Where to send back: a target named in the panel's OSC settings, or host:port. Empty: the computer the last message came from.">
          <input class="val" value={selectedBinding?.sendTo ?? ''} placeholder="the sender" onchange={(e) => setBindingProp('sendTo', e.target.value.trim())} />
        </PropertyCell>
      {:else if isMidiControl}
        <PropertyCell label="Message" span={2} hint="Which MIDI message. CC and aftertouch are two-way; velocity, poly pressure and bend can only be followed.">
          <select class="val" value={selectedBinding?.message ?? 'cc'} onchange={(e) => setBindingMessage(e.target.value)}>
            {#each MIDI_CONTROL_MESSAGES as message}
              <option value={message.id}>{message.label}{message.sends ? '' : ' (in only)'}</option>
            {/each}
          </select>
        </PropertyCell>
        {#if selectedBinding?.message === 'cc' || !selectedBinding?.message}
          <PropertyCell label="Controller" span={2} hint="CC number, 0-127. The control both sends this and follows it.">
            <input class="val" data-tour="binding-controller" type="number" min="0" max="127" value={selectedBinding?.controller ?? 0} onchange={(e) => setBindingProp('controller', Math.max(0, Math.min(127, Math.round(Number(e.target.value) || 0))))} />
          </PropertyCell>
        {:else if selectedBinding?.message === 'nrpn' || selectedBinding?.message === 'rpn'}
          <PropertyCell label="Number MSB" span={1} hint="Parameter number, high half — CC 99 for an NRPN, CC 101 for an RPN. Manuals print these as MSB:LSB.">
            <input class="val" type="number" min="0" max="127" value={selectedBinding?.parameterMsb ?? 0} onchange={(e) => setBindingProp('parameterMsb', Math.max(0, Math.min(127, Math.round(Number(e.target.value) || 0))))} />
          </PropertyCell>
          <PropertyCell label="Number LSB" span={1} hint="Parameter number, low half — CC 98 for an NRPN, CC 100 for an RPN.">
            <input class="val" type="number" min="0" max="127" value={selectedBinding?.parameterLsb ?? 0} onchange={(e) => setBindingProp('parameterLsb', Math.max(0, Math.min(127, Math.round(Number(e.target.value) || 0))))} />
          </PropertyCell>
          <PropertyCell label="Resolution" span={1} hint="7-bit sends Data Entry MSB only (0-127). 14-bit adds the LSB (0-16383). The wire cannot say which the device means — and for RPN 0:0 the two bytes are semitones and cents, not one number.">
            <select class="val" value={selectedBinding?.valueResolution ?? 7} onchange={(e) => setBindingProp('valueResolution', Number(e.target.value) === 14 ? 14 : 7)}>
              <option value={7}>7-bit</option>
              <option value={14}>14-bit</option>
            </select>
          </PropertyCell>
          <PropertyCell label="Null after" span={1} hint="Deselect the parameter after sending (CC 99/98 = 127), so a later Data Entry cannot land on it.">
            <PropertyToggle value={selectedBinding?.nullAfterSend === true} onchange={() => setBindingProp('nullAfterSend', !(selectedBinding?.nullAfterSend === true))} />
          </PropertyCell>
        {/if}
        <PropertyCell label="Channel" span={2} hint="0 listens on any channel and sends on 1. 1-16 is exact both ways.">
          <input class="val" type="number" min="0" max="16" value={selectedBinding?.channel ?? 0} onchange={(e) => setBindingProp('channel', Math.max(0, Math.min(16, Math.round(Number(e.target.value) || 0))))} />
        </PropertyCell>
      {:else}
        <PropertyCell label="Parameter" span={2} hint="Semantic parameter id from the device profile.">
          <input class="val" value={selectedBinding?.parameterId ?? ''} placeholder="filter.cutoff" onchange={(e) => setBindingProp('parameterId', e.target.value)} />
        </PropertyCell>
      {/if}
      {#if !isMidiControl && !isOscControl}
      <PropertyCell label="Type" span={2} hint="Semantic parameter type. Dragging from the parameter browser fills this automatically.">
        <select class="val" value={selectedBinding?.parameterType ?? ''} onchange={(e) => setBindingProp('parameterType', e.target.value)}>
          <option value="">Auto / unspecified</option>
          <option value="integer">Integer</option>
          <option value="float">Float</option>
          <option value="choice">Choice</option>
          <option value="boolean">Boolean</option>
          <option value="momentary">Momentary</option>
          <option value="action">Action</option>
        </select>
      </PropertyCell>
      <PropertyCell label="Adopt" span={1} hint="Allow this component to adopt compatible metadata from the parameter.">
        <PropertyToggle value={selectedBinding?.adoptMetadata !== false} onchange={() => setBindingProp('adoptMetadata', !(selectedBinding?.adoptMetadata !== false))} />
      </PropertyCell>
      {/if}
      {#if !isOscControl}
      <PropertyCell label="Dry Run" span={1} tour="binding-dryrun" hint="Compile and monitor the transaction without sending to hardware.">
        <PropertyToggle value={selectedBinding?.dryRun !== false} onchange={() => setBindingProp('dryRun', !(selectedBinding?.dryRun !== false))} />
      </PropertyCell>
      <PropertyCell label="Feedback" span={1} hint="Receive backend parameter updates for this binding.">
        <PropertyToggle value={selectedBinding?.feedback?.receiveUpdates !== false} onchange={() => setFeedbackProp('receiveUpdates', !(selectedBinding?.feedback?.receiveUpdates !== false))} />
      </PropertyCell>
      <PropertyCell label="Echo" span={1} hint="Ignore obvious echoes of messages sent by {PRODUCT_NAME}.">
        <PropertyToggle value={selectedBinding?.feedback?.ignoreOwnEchoes !== false} onchange={() => setFeedbackProp('ignoreOwnEchoes', !(selectedBinding?.feedback?.ignoreOwnEchoes !== false))} />
      </PropertyCell>
      {/if}
    </PropertySection>
  {:else}
    <div class="placeholder">No device bindings yet.</div>
  {/if}
{/if}

<style>
  .binding-status { color: #BBB; font-size: 11px; line-height: 1.45; white-space: normal; }
  .binding-links { display: flex; gap: 12px; margin-top: 3px; }
  .binding-links button { background: none; border: 0; padding: 0; color: var(--pp-accent, #71B8F1); font: inherit; font-size: 11px; cursor: pointer; }
  .binding-links button:hover { text-decoration: underline; }
  .placeholder {
    padding: 16px;
    color: #777;
    font-size: 11px;
  }

  .val { box-sizing: border-box; width: 100%; min-width: 0; height: var(--pp-field-height, 26px); padding: var(--pp-field-padding, 0 6px); background: var(--pp-field-bg, #1A1A1A); border: 1px solid var(--pp-field-border, #333); border-radius: var(--pp-field-radius, 3px); color: var(--pp-field-fg, #DDD); font-size: var(--pp-field-font, 11px); font-family: inherit; outline: none; }

  .action-btn {
    width: 100%;
    background: #252525;
    border: 1px solid #3B3B3B;
    border-radius: 3px;
    color: #DDD;
    font-size: 11px;
    padding: 4px 8px;
    cursor: pointer;
    font-family: inherit;
  }

  .action-btn:hover:not(:disabled) {
    border-color: #5B9BD5;
    color: #FFF;
  }

  .action-btn:disabled {
    opacity: 0.4;
    cursor: default;
  }

  .action-btn.danger:hover:not(:disabled) {
    border-color: #D56B6B;
  }

  .port-list {
    color: #AAA;
    font-size: 11px;
    white-space: nowrap;
    overflow: hidden;
    text-overflow: ellipsis;
  }
</style>
