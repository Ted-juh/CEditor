<script>
  /** SavedPiece.svelte — SavedBar for what has a file of its own (HostService_10.cpp). `kind` is the file's
   *  kind, `id` what is open now, and `place` goes along with Open, to say where it goes. `also` are kinds
   *  that can be opened here too, each with the word that says so in the list. */
  import { deleteSaved, hostState, openSaved, refreshSaved, saveAs } from '../stores/instrumentHost.js';
  import SavedBar from './SavedBar.svelte';

  let { kind, label, id = '', suggested = '', place = {}, also = {}, showName = true, nosave = '', disabled = '', onopened = null } = $props();
  const key = (of, name) => `${of}/${name}`;
  const mark = $derived.by(() => {
    const as = $hostState.saved.marks[id];
    return as && (as.kind === kind || also[as.kind]) ? as : null;
  });
  const items = $derived([kind, ...Object.keys(also)].flatMap((of) =>
    ($hostState.saved.lists[of] ?? []).map((row) => ({ id: key(of, row.name), kind: of, name: row.name, note: also[of] }))));
</script>

<SavedBar kind={label} testid={`${kind}-saved`} name={mark?.name ?? ''} changed={mark?.changed ?? false} currentId={mark ? key(mark.kind, mark.name) : ''}
  {items} {suggested} {showName} {nosave} {disabled} onlist={refreshSaved}
  onopen={(item) => { openSaved(item.kind, item.name, { id, ...place }); onopened?.(); }}
  onsave={(name) => saveAs(name ? kind : mark?.kind ?? kind, id, name)} ondelete={(item) => deleteSaved(item.kind, item.name)} />
