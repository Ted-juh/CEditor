<script>
  import { onDestroy, onMount, tick } from 'svelte';
  import { available, call, listen } from './bridge.js';
  import Stash from './Stash.svelte';
  import { appendBatch, filterRows, formatTime } from './midiDescribe.js';
  import { chosenOutput, portKey, tickMessage } from './ports.js';
  import { createNamer, loadProfile } from '../shared/profileNames.js';
  import { atFollowEdge, monitorCopyText, monitorRange } from '../shared/midiMonitorList.js';
  import About from './About.svelte';
  import Interrogate from './Interrogate.svelte';
  import { currentPatchRequest } from './interrogate.js';
  import OutputPanel from './OutputPanel.svelte';

  let state = $state(null);
  let rows = $state.raw([]);
  let nextNumber = 1;
  let dropped = $state(0);
  let interrogate = $state();
  let paused = $state(false);
  let heldWhilePaused = $state(0);
  let filterText = $state('');
  let follow = $state(true);
  let showAbout = $state(false);
  let lastError = $state('');
  let stash = $state();
  let list = $state();
  const rowHeight = 22;
  let scrollTop = $state(0);
  let clientHeight = $state(0);
  let copyStatus = $state('');
  let copyTimer;
  onDestroy(() => clearTimeout(copyTimer));
  // The device profiles chosen for inputs, by file name: { summary, namer } or { error }. Only the
  // ones chosen are read; the library of every profile is some 400 MB.
  let profiles = $state({});
  const loading = new Set();

  const portNames = $derived(
    Object.fromEntries((state?.ports ?? []).filter((p) => p.open).map((p) => [p.id, p.label || p.displayName])));
  const shown = $derived(filterRows(rows, filterText));
  const range = $derived(monitorRange(shown.length, { scrollTop, clientHeight }, rowHeight));
  const openCount = $derived((state?.ports ?? []).filter((p) => p.open).length);
  // Which profile each open input names its messages from, by the input's number in a batch.
  const profileByPort = $derived(
    Object.fromEntries((state?.ports ?? []).filter((p) => p.open && p.profile?.fileName).map((p) => [p.id, p.profile.fileName])));
  const problems = $derived(
    [state?.systemProblem, state?.settingsProblem, state?.saveProblem, lastError].filter(Boolean));

  // "Look again": the program lists the ports afresh and retries every ticked input that is not
  // open, such as one another program held and has let go of, which no device change announces.
  async function refresh() {
    try {
      state = await call('refresh');
    } catch (e) {
      lastError = e.message;
    }
  }

  async function togglePort(port) {
    lastError = '';
    try {
      const answer = await call('setPortOpen', {
        displayName: port.displayName,
        portName: port.portName,
        deviceName: port.deviceName ?? '',
        handle: port.handle ?? '',
        open: !port.wanted,
      });
      state = answer;
      lastError = tickMessage(answer);
    } catch (e) {
      lastError = e.message;
    }
  }

  // Thru: this input's messages go on to the output as they arrive (MidiOutputs.h).
  async function toggleThru(port) {
    lastError = '';
    try {
      const answer = await call('setThru', {
        displayName: port.displayName, portName: port.portName, deviceName: port.deviceName ?? '', on: !port.thru,
      });
      state = answer;
      lastError = answer?.warning ?? '';
    } catch (e) {
      lastError = e.message;
    }
  }

  const hasOutput = $derived((state?.outputs ?? []).some((o) => o.chosen));

  async function changeApi(event) {
    lastError = '';
    try {
      state = await call('setApi', event.currentTarget.value);
    } catch (e) {
      lastError = e.message;
    }
  }

  async function setFilter(name, value) {
    try {
      state = await call('setFilter', { [name]: value });
    } catch (e) {
      lastError = e.message;
    }
  }

  function prepared(loaded) {
    return { summary: loaded.summary, namer: createNamer(loaded), patch: id => currentPatchRequest(loaded.profile, id) };
  }

  // A profile the program remembers for an input, read once and kept for as long as the page runs.
  async function readProfile(fileName) {
    if (profiles[fileName] || loading.has(fileName)) return;
    loading.add(fileName);
    try {
      const answer = await call('readProfile', { fileName });
      const loaded = loadProfile(answer?.text ?? '');
      profiles[fileName] = loaded.ok ? prepared(loaded) : { error: loaded.error };
    } catch (e) {
      profiles[fileName] = { error: e.message };
    } finally {
      loading.delete(fileName);
    }
  }

  $effect(() => {
    for (const port of state?.ports ?? []) if (port.profile?.fileName) readProfile(port.profile.fileName);
  });

  // Checked here before the program keeps it, so a file that is not a profile is refused at once.
  async function chooseProfile(port, event) {
    const file = event.currentTarget.files?.[0];
    event.currentTarget.value = '';
    if (!file) return;
    lastError = '';
    try {
      const text = await file.text();
      const loaded = loadProfile(text);
      if (!loaded.ok) {
        lastError = `${file.name}: ${loaded.error}`;
        return;
      }
      const answer = await call('setPortProfile', {
        displayName: port.displayName, portName: port.portName, deviceName: port.deviceName ?? '',
        fileName: file.name, text,
      });
      // The program answers a refusal with its state and an error beside it (bridge.js). Then
      // nothing was stored, and the page keeps what it showed: the profile already held under that
      // name may be another input's.
      state = answer;
      if (answer?.error) {
        lastError = `${file.name}: ${answer.error}`;
        return;
      }
      profiles[file.name] = prepared(loaded);
    } catch (e) {
      lastError = e.message;
    }
  }

  async function forgetProfile(port) {
    lastError = '';
    try {
      const answer = await call('setPortProfile', {
        displayName: port.displayName, portName: port.portName, deviceName: port.deviceName ?? '',
        fileName: port.profile?.fileName ?? '', text: '',
      });
      state = answer;
      if (answer?.error) lastError = answer.error;
    } catch (e) {
      lastError = e.message;
    }
  }

  function nameOf(bytes, port) {
    const fileName = profileByPort[port];
    return fileName ? profiles[fileName]?.namer?.name(bytes, String(port)) ?? null : null;
  }

  function displayedBytes(row) {
    return row.length > row.hex.split(' ').length ? row.hex + ' …' : row.hex;
  }

  async function copyShown() {
    // appendBatch already named these messages in arrival order. Never feed
    // them through a live NRPN reader again when copying a filtered subset.
    const count = shown.length;
    const text = monitorCopyText(shown.map(row => ({
      time: formatTime(row.t), device: row.portName, channel: row.channel,
      type: row.kind, detail: row.detail, parameter: row.parameter, hex: displayedBytes(row),
    })));
    if (!text) return;
    try {
      if (navigator.clipboard?.writeText) {
        await navigator.clipboard.writeText(text);
      } else {
        // A local webview may not expose the secure-context Clipboard API.
        const field = document.createElement('textarea');
        field.value = text;
        field.style.cssText = 'position:fixed;left:-10000px;top:0';
        const focus = document.activeElement;
        document.body.append(field);
        try {
          field.select();
          if (!document.execCommand('copy')) throw new Error('Clipboard unavailable');
        } finally {
          field.remove();
          focus?.focus();
        }
      }
      copyStatus = `Copied ${count}`;
    } catch {
      copyStatus = 'Copy failed';
    }
    clearTimeout(copyTimer);
    copyTimer = setTimeout(() => { copyStatus = ''; }, 2000);
  }

  function clear() {
    follow = true;
    scrollTop = 0;
    copyStatus = '';
    rows = [];
    dropped = 0;
    heldWhilePaused = 0;
  }

  async function receive(batch) {
    dropped += Number(batch?.dropped) || 0;
    if (paused) {
      heldWhilePaused += batch?.messages?.length ?? 0;
      return;
    }
    interrogate?.receive(batch);
    const result = appendBatch(rows, batch, nextNumber, portNames, nameOf);
    rows = result.rows;
    nextNumber = result.nextNumber;
    if (follow) {
      await tick();
      if (list && follow) {
        list.scrollTop = list.scrollHeight;
        scrollTop = list.scrollTop;
      }
    }
  }

  function onScroll() {
    if (!list) return;
    scrollTop = list.scrollTop;
    follow = atFollowEdge(list);
  }

  onMount(() => {
    if (!available()) return;
    // The receiver first, then "pageReady": the program holds MIDI back until it hears that.
    const stop = listen({ onBatch: receive, onState: (s) => { state = s; stash?.updateSend(s); } });
    call('pageReady').then((s) => (state = s), (e) => (lastError = e.message));
    return stop;
  });
</script>

<div class="app">
  <header>
    <h1>INFOrmant <span class="sub">MIDI monitor</span></h1>
    {#if state}
      <label class="field">
        MIDI system
        <select value={state.api} onchange={changeApi} data-testid="api">
          {#each state.apis as api (api.name)}
            <option value={api.name}>{api.displayName}</option>
          {/each}
        </select>
      </label>
      <label class="check">
        <input type="checkbox" checked={state.showClock}
               onchange={(e) => setFilter('showClock', e.currentTarget.checked)} />
        Clock
      </label>
      <label class="check">
        <input type="checkbox" checked={state.showActiveSensing}
               onchange={(e) => setFilter('showActiveSensing', e.currentTarget.checked)} />
        Active Sensing
      </label>
    {/if}
    <span class="spacer"></span>
    <input class="search" type="search" placeholder="Find" title="Find words or bytes: Note, CC 74, F0 41 …" bind:value={filterText} />
    <button onclick={() => { paused = !paused; if (!paused) heldWhilePaused = 0; }} class:on={paused}>
      {paused ? 'Resume' : 'Pause'}
    </button>
    <button onclick={copyShown} disabled={!shown.length} title="Copy all matching messages">Copy</button>
    <button onclick={clear}>Clear</button>
    <button onclick={() => (showAbout = true)}>About</button>
  </header>

  {#if !available()}
    <p class="notice">This page only works inside the INFOrmant program. Start INFOrmant to see MIDI.</p>
  {/if}
  {#each problems as problem (problem)}
    <p class="notice" role="alert">{problem}</p>
  {/each}

  <main>
    <aside>
      <h2>Inputs</h2>
      {#if state && !state.ports.length}
        <p class="quiet">No MIDI inputs found. Connect a synth or a MIDI interface; it appears here by itself.</p>
      {/if}
      <ul data-testid="ports">
        {#each state?.ports ?? [] as port (portKey(port))}
          <li class:open={port.open} class:absent={!port.present}>
            <label>
              <input type="checkbox" checked={port.wanted} onchange={() => togglePort(port)} />
              <span class="name" title={port.portName}>{port.label || port.displayName}</span>
            </label>
            {#if hasOutput && (port.open || port.thru)}
              <label class="thru" title="Pass what arrives on this input on to the output">
                <input type="checkbox" checked={port.thru} onchange={() => toggleThru(port)} />
                Thru
              </label>
            {/if}
            {#if port.open}
              <span class="status ok">listening</span>
            {:else if port.wanted && !port.present}
              <span class="status">not connected; opens when it is</span>
            {/if}
            {#if port.error}
              <p class="port-error" role="alert">{port.error}</p>
            {/if}
            <div class="profile">
              {#if port.profile?.fileName}
                {@const chosen = profiles[port.profile.fileName]}
                <span class="profile-name" title={port.profile.fileName}>
                  {chosen?.summary?.name ?? port.profile.fileName}
                </span>
                {#if chosen?.summary}
                  <span class="quiet" title="Parameters this profile can name when the synth sends them">
                    {chosen.summary.recognised} of {chosen.summary.parameters} parameters
                  </span>
                {:else if chosen?.error}
                  <span class="port-error" role="alert">{chosen.error}</span>
                {/if}
                <button class="link" onclick={() => forgetProfile(port)}>Forget</button>
              {:else}
                <label class="link" title="Choose the device profile of the synth on this input, to see parameter names">
                  Profile…
                  <input type="file" accept=".json,application/json" hidden onchange={(e) => chooseProfile(port, e)} />
                </label>
              {/if}
            </div>
          </li>
        {/each}
      </ul>
      <button class="link" onclick={refresh}>Look again</button>
      {#if state}
        <Stash bind:this={stash} output={state.outputs?.find(o => o.chosen && o.open)} />
      {/if}
      {#if state?.systemNote}
        <p class="quiet note" data-testid="system-note">{state.systemNote}</p>
      {/if}
      {#if state}
        <OutputPanel programState={state} onstate={(next) => (state = next)} onerror={(text) => (lastError = text)} />
        <Interrogate bind:this={interrogate} output={chosenOutput(state)} ports={state.ports} {profiles} {paused} />
      {/if}
    </aside>

    <section class="messages">
      <div class="head row">
        <span>Time</span><span>Input</span><span>Ch</span><span>Message</span><span>Details</span><span>Parameter</span><span>Bytes</span>
      </div>
      <div class="list" bind:this={list} bind:clientHeight style:--row-height={rowHeight + 'px'} onscroll={onScroll} data-testid="messages">
        <div aria-hidden="true" style:height={range.before + 'px'}></div>
        {#each shown.slice(range.start, range.end) as row, i (row.number)}
          <div class="row" class:alternate={(range.start + i) % 2 === 1} class:sysex={row.kind === 'SysEx'} class:system={row.channel === null && row.kind !== 'SysEx'}
               class:plumbing={row.plumbing}>
            <span class="time">{formatTime(row.t)}</span>
            <span class="port" title={row.portName}>{row.portName}</span>
            <span class="ch">{row.channel ?? ''}</span>
            <span class="kind">{row.kind}
              {#if row.kind === 'SysEx'}
                {@const whole = row.capture || (row.hex.endsWith(' F7') && row.hex.split(' ').length === row.length)}
                <button class="stash" disabled={!whole}
                        title={whole ? 'Save this patch' : 'Needs a complete SysEx message under 1 MiB'}
                        onclick={() => stash?.choose(row)}>Stash</button>
              {/if}
            </span>
            <span class="detail">{row.detail}</span>
            <span class="parameter" title={row.parameter}>{row.parameter}</span>
            <span class="hex" title={row.hex}>{displayedBytes(row)}</span>
          </div>
        {/each}
        <div aria-hidden="true" style:height={range.after + 'px'}></div>
        {#if rows.length && !shown.length}
          <p class="quiet empty">No matching messages.</p>
        {:else if !rows.length && openCount}
          <p class="quiet empty">Listening on {openCount} {openCount === 1 ? 'input' : 'inputs'}. Play something.</p>
        {:else if !rows.length && state}
          <p class="quiet empty">Tick an input on the left to see its messages.</p>
        {/if}
      </div>
    </section>
  </main>

  <footer>
    <span role="status">{copyStatus}</span>
    <span>{rows.length} {rows.length === 1 ? 'message' : 'messages'}{filterText ? `, ${shown.length} shown` : ''}</span>
    {#if paused && heldWhilePaused}<span>{heldWhilePaused} arrived while paused (not kept)</span>{/if}
    {#if dropped}<span class="warn">{dropped} dropped: they came faster than the window could show</span>{/if}
    <span class="spacer"></span>
    {#if state}<span class="quiet" title="Settings are kept here">{state.dataFolder}</span>{/if}
  </footer>

  {#if showAbout}
    <About version={state?.version ?? ''} onclose={() => (showAbout = false)} />
  {/if}
</div>

<style>
  :global(html), :global(body) { margin: 0; height: 100%; background: #17181b; color: #e4e4e7;
    font: 13px/1.4 system-ui, -apple-system, 'Segoe UI', sans-serif; }
  :global(#app) { height: 100%; }
  .app { display: flex; flex-direction: column; height: 100%; }
  header, footer { display: flex; align-items: center; gap: 12px; padding: 8px 12px; background: #202227; }
  header { border-bottom: 1px solid #2e3138; white-space: nowrap; flex-wrap: wrap; }
  footer { border-top: 1px solid #2e3138; font-size: 12px; }
  h1 { font-size: 15px; margin: 0; font-weight: 600; }
  h2 { font-size: 12px; text-transform: uppercase; letter-spacing: 0.06em; color: #9ca3af; margin: 0 0 8px; }
  .sub { font-weight: 400; color: #9ca3af; }
  .spacer { flex: 1; }
  .field, .check { display: flex; align-items: center; gap: 6px; color: #c4c4cc; }
  select, input.search, button { background: #2a2d34; color: inherit; border: 1px solid #3a3e47;
    border-radius: 4px; padding: 4px 8px; font: inherit; }
  input.search { flex: 0 1 220px; min-width: 110px; }
  button { cursor: pointer; }
  button:hover { background: #343842; }
  button.on { background: #6b4f12; border-color: #a77a1c; }
  button.link { background: none; border: none; color: #7cb2ff; padding: 0; margin-top: 8px; }
  .notice { margin: 0; padding: 8px 12px; background: #3b2a12; color: #fcd9a0; border-bottom: 1px solid #5a3f17; }
  main { flex: 1; display: flex; min-height: 0; }
  aside { width: 260px; padding: 12px; border-right: 1px solid #2e3138; overflow: auto; }
  ul { list-style: none; margin: 0; padding: 0; }
  li { padding: 6px 0; border-bottom: 1px solid #25272d; }
  li label { display: flex; gap: 8px; align-items: center; cursor: pointer; }
  li.absent .name { color: #8b8f98; font-style: italic; }
  li label.thru { margin: 2px 0 0 24px; font-size: 12px; color: #c4c4cc; gap: 6px; }
  .status { display: block; margin-left: 24px; font-size: 11px; color: #9ca3af; }
  .status.ok { color: #6ee7a7; }
  .port-error { margin: 4px 0 0 24px; font-size: 12px; color: #fca5a5; }
  .quiet { color: #8b8f98; }
  .note { font-size: 12px; margin: 12px 0 0; }
  .warn { color: #fca5a5; }
  .messages { flex: 1; display: flex; flex-direction: column; min-width: 0; }
  .list { flex: 1; overflow: auto; font-family: ui-monospace, 'Cascadia Mono', Consolas, monospace; font-size: 12px; }
  .row { display: grid; grid-template-columns: 90px 150px 32px 130px minmax(140px, 1fr) minmax(140px, 1fr) minmax(110px, 1fr);
    gap: 10px; padding: 2px 12px; white-space: nowrap; }
  .row > span { overflow: hidden; text-overflow: ellipsis; }
  .head { background: #1c1e22; color: #9ca3af; font-size: 11px; text-transform: uppercase;
    letter-spacing: 0.05em; padding-top: 6px; padding-bottom: 6px; border-bottom: 1px solid #2e3138; }
  .list .row { height: var(--row-height); box-sizing: border-box; }
  .list .row.alternate { background: #1b1c20; }
  .row.sysex .kind { color: #c4b5fd; }
  .row.system .kind { color: #93c5fd; }
  button.stash { font-size: 11px; padding: 0 5px; line-height: 15px; vertical-align: middle; }
  .time, .hex { color: #9ca3af; }
  .parameter { color: #fde68a; }
  .row.plumbing { opacity: 0.55; }
  .profile { margin: 4px 0 0 24px; display: flex; flex-wrap: wrap; gap: 2px 8px; align-items: baseline; font-size: 12px; }
  .profile .link { margin-top: 0; cursor: pointer; color: #7cb2ff; }
  .profile-name { color: #e4e4e7; }
  .empty { padding: 24px 12px; font-family: system-ui, sans-serif; }
</style>
