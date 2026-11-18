<script>
  import { hostState, hostRackCaptures, assignmentSounds, requestAssignmentSounds } from '../../stores/instrumentHost.js';
  let { onpick, pagesOnly = false } = $props();
  let query = $state('');
  let open = $state(false);
  $effect(() => {
    if (!open || pagesOnly) return;
    const text = query.trim();
    const timer = setTimeout(()=>requestAssignmentSounds(text),120);
    return () => clearTimeout(timer);
  });
  let sources = $derived([
    ...(pagesOnly ? [] : $hostRackCaptures.filter(r => r.available).map(r => ({ kind:'rack', id:r.recordId, name:r.name }))),
    ...$hostState.rack.pages.map(p => ({ kind:'page', id:p.pageId, name:p.name })),
    ...(pagesOnly || $assignmentSounds.query !== query.trim() ? [] : $assignmentSounds.records
      .filter(r=>r.available && !r.isEffect && r.sourceType!=='hardwarePatch')
      .map(r=>({kind:'sound',id:r.recordId,name:r.name})))
  ].filter(row => row.name.toLowerCase().includes(query.trim().toLowerCase())));
  function start(event,row) {
    event.dataTransfer.effectAllowed = 'copy';
    event.dataTransfer.setData('text/plain',row.name);
    onpick(row);
  }
</script>
<details class="library" bind:open>
  <summary>{pagesOnly ? 'Assign a control page' : 'Assign racks, pages and sounds'}</summary>
  <input type="search" aria-label="Filter assignments" placeholder="Filter by name" bind:value={query} />
  <div class="sources" role="list">
    {#each sources as row (row.kind + row.id)}
      <span class="source" role="listitem" draggable="true" ondragstart={e => start(e,row)} ondragend={() => onpick(null)}>
        <small>{row.kind}</small> {row.name}
      </span>
    {:else}<small>No matches</small>{/each}
  </div>
</details>
<style>
  .library { margin:4px 0; color:var(--host-text); }
  summary { cursor:pointer; }
  input { margin:6px 0; max-width:100%; }
  .sources { display:flex; flex-wrap:wrap; gap:4px; max-height:9rem; overflow:auto; }
  .source { cursor:grab; border:1px solid var(--host-line); border-radius:4px; padding:4px 8px; }
  small { color:var(--host-text-soft); }
</style>
