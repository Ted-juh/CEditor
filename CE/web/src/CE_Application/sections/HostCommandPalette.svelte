<script>
  import { onMount, tick } from 'svelte';
  import { hostState, runPerformanceCommand, hostPaletteSounds, requestPaletteSounds, undoHostEdit, redoHostEdit, hostPanic, transportPlay, transportStop,
    addRackPart, focusRackPart, setTempo, setPartMidiRules, loadInstrument, loadLibraryRecord, setlistGo } from '../stores/instrumentHost.js';
  import { paletteResults } from '../utils/hostCommandPalette.js';
  import { readStoredJson, writeStoredJson } from '../utils/localStorageState.js';
  let { onclose } = $props();
  const actions = { undoHostEdit, redoHostEdit, panic: hostPanic, transportPlay, transportStop, addPart: addRackPart,
    focusPart: focusRackPart, setTempo, setPartMidiRules, loadInstrument, loadLibraryRecord, setlistGo };
  let dialog, field;
  let query = $state('');
  let active = $state(0);
  const stored = readStoredJson('hostage.palette.recent', []);
  const recent = Array.isArray(stored) ? stored : [];
  let soundQuery = $derived(query.trim().replace(/^load(?:\s+|$)/i, '').trim());
  $effect(() => {
    const search = soundQuery;
    if (!search) return;
    const timer = setTimeout(() => requestPaletteSounds(search), 100);
    return () => clearTimeout(timer);
  });
  let results = $derived(paletteResults(query, $hostState,
    $hostPaletteSounds.query === soundQuery ? $hostPaletteSounds.records : [], recent));
  let part = $derived($hostState.rack.parts.find(p => p.partId === $hostState.rack.focusedPartId));
  onMount(() => { dialog.showModal(); field.focus(); });
  function run(row) {
    if (!row) return;
    if (row.prompt) {
      query = row.label + ' ';
      active = 0;
      field.focus();
      return;
    }
    writeStoredJson('hostage.palette.recent', [row.id, ...recent.filter(id => id !== row.id)].slice(0, 20));
    dialog.close();
    if (row.action) runPerformanceCommand(row.action, row.target, row.value);
    else actions[row.command](...row.args);
  }
  async function navigate(event) {
    if (event.key === 'Enter') { event.preventDefault(); run(results[active]); return; }
    if (!['ArrowDown', 'ArrowUp'].includes(event.key)) return;
    event.preventDefault();
    active = Math.max(0, Math.min(results.length - 1, active + (event.key === 'ArrowDown' ? 1 : -1)));
    await tick();
    dialog.querySelector('[aria-selected="true"]')?.scrollIntoView({block:'nearest'});
  }
</script>
<dialog bind:this={dialog} aria-label="HoSTage commands" {onclose}>
  <input bind:this={field} bind:value={query} oninput={() => active = 0} onkeydown={navigate}
    placeholder="Search commands, sounds, parts or songs" aria-label="Search commands"
    role="combobox" aria-expanded="true" aria-controls="host-command-results"
    aria-activedescendant={results[active] ? 'host-command-' + active : undefined} />
  <div role="listbox" id="host-command-results" aria-label="Commands">
    {#each results.slice(0, Math.max(50, active + 1)) as row, index (row.id)}
      <button type="button" role="option" id={'host-command-' + index} aria-selected={active === index}
        tabindex="-1" onclick={() => run(row)}>{row.label}<small>{row.hint}</small></button>
    {:else}
      <p>No matching commands</p>
    {/each}
  </div>
  <footer>{part ? 'Part · ' + (part.name || part.pluginName || 'Empty') : 'Rack'}</footer>
</dialog>
<style>
  dialog { width:min(34rem, 90vw); background:var(--skin-card, #181f26); color:var(--skin-text, #eef2f5); border:1px solid var(--skin-gridS, #465868); padding:.75rem; border-radius:6px; }
  dialog::backdrop { background:#0008; }
  input { box-sizing:border-box; width:100%; padding:.65rem; background:var(--skin-bg, #11171c); color:inherit; border:1px solid var(--skin-gridS, #607582); }
  [role=listbox] { max-height:42vh; overflow:auto; margin:.5rem 0; }
  button { display:flex; justify-content:space-between; align-items:center; gap:1rem; width:100%; color:inherit; background:transparent; border:0; padding:.45rem .6rem; text-align:left; }
  button[aria-selected=true], button:hover { background:var(--host-accent-surface, #25465a); }
  small, footer { color:var(--skin-label, #b5c6d2); }
</style>
