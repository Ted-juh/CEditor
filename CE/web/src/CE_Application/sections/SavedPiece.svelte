<script>
  /** SavedPiece.svelte — SavedBar for what has a file of its own (HostService_10.cpp). `kind` is the file's
   *  kind, `id` what is open now, and `place` goes along with Open, to say where it goes. */
  import { deleteSaved, hostState, openSaved, refreshSaved, saveAs } from '../stores/instrumentHost.js';
  import SavedBar from './SavedBar.svelte';

  let { kind, label, id = '', suggested = '', place = {}, showName = true, nosave = '', disabled = '', onopened = null } = $props();
  const mark = $derived($hostState.saved.marks[id]);
  const items = $derived(($hostState.saved.lists[kind] ?? []).map((row) => ({ id: row.name, name: row.name })));
</script>

<SavedBar kind={label} testid={`${kind}-saved`} name={mark?.name ?? ''} changed={mark?.changed ?? false} currentId={mark?.name ?? ''}
  {items} {suggested} {showName} {nosave} {disabled} onlist={refreshSaved}
  onopen={(item) => { openSaved(kind, item.name, { id, ...place }); onopened?.(); }}
  onsave={(name) => saveAs(kind, id, name)} ondelete={(item) => deleteSaved(kind, item.name)} />
