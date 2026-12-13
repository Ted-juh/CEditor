<script module>
  import { writable } from 'svelte/store';
  // How many canvases show the notice as a card; while one does, the window's row stays empty.
  const cards = writable(0);
</script>

<script>
  /**
   * Edit on Panel (piece C, stores/setFromControl.js): while a family's control is placed on the
   * panel to style, a notice says so and offers Apply to Set (the Apply window, which takes the
   * placed control away once applied) or Cancel (which takes it away now).
   *
   * On the panel canvas it is a card in CanvasNotices, over the canvas's bottom-left corner, with
   * the paused-scripts notice when both show (placement="card"). It was a row of the window above
   * the status bar, as that notice was: the canvas was shorter while it showed and centred the
   * panel in what was left, so the panel moved when the control was placed, and again when Apply
   * or Cancel took the row away. Where no canvas shows the panel it is still that row
   * (placement="row"). The card's × folds it to a chip naming the family, which opens it again; a
   * new session opens it by itself.
   */
  import { onMount } from 'svelte';
  import Palette from 'lucide-svelte/icons/palette';
  import NoticeCard from '../components/NoticeCard.svelte';
  import { panels } from '../stores/panels.js';
  import { controlSetLibrary } from '../stores/controlSetLibrary.js';
  import { endSetEditSession, requestApplyToSet, setEditSession } from '../stores/setFromControl.js';
  import { getControlSet } from '../models/controlSets.js';
  import { findControlById } from '../utils/containment.js';

  const FAMILY = {
    Knob: 'Knob', Slider: 'Slider', Button: 'Button', MomentaryButton: 'Momentary Button', ToggleButton: 'Switch',
    TimedButton: 'Timed Button', OneShotButton: 'One-shot Button', Meter: 'Meter', ProgressBar: 'Progress Bar',
  };

  let { placement = 'row' } = $props();
  const card = $derived(placement === 'card');

  let session = $derived($setEditSession);
  let panel = $derived(session ? $panels.find((entry) => entry.id === session.panelId) ?? null : null);
  // Gone if the placed control is: deleted by hand, or its panel closed.
  let placed = $derived(panel ? findControlById(panel.controls, session.controlId) : null);
  let setName = $derived(session ? (getControlSet(session.setId, { document: panel?.controlSets, library: $controlSetLibrary })?.name ?? session.setId) : '');
  let family = $derived(session ? (FAMILY[session.type] ?? session.type.replace(/([a-z])([A-Z])/g, '$1 $2')) : '');
  // The session it was folded on: a new one is a new object, and opens the card again.
  let foldedOn = $state.raw(null);
  const shown = $derived(!!(session && placed) && (card || $cards === 0));

  $effect(() => {
    if (session && !placed) setEditSession.set(null);
  });

  onMount(() => {
    if (placement !== 'card') return;
    cards.update((n) => n + 1);
    return () => cards.update((n) => n - 1);
  });
</script>

{#snippet body(inCard)}
  <strong>Editing {setName}'s {family}.</strong>
  <span class:stacked={inCard}>Style it in the properties panel, then apply its look to the set.</span>
  <div class="actions" class:end={inCard}>
    <button class="primary" onclick={() => requestApplyToSet(session.controlId, null, session.panelId)}>Apply to Set</button>
    <button onclick={() => endSetEditSession({ remove: true })}>Cancel</button>
  </div>
{/snippet}

{#if shown}
  {#if card}
    <NoticeCard class="set-edit" tone="blue" folded={foldedOn !== null && foldedOn === session}
      chip="Editing {family}" icon={Palette} chipTitle="Editing {setName}'s {family}. Show the notice to apply it to the set or cancel."
      foldLabel="Hide the Edit on Panel notice" foldTitle="Hide this notice. The control stays on the panel; the chip it leaves opens it again."
      onfold={() => { foldedOn = session; }} onunfold={() => { foldedOn = null; }}>
      {@render body(true)}
    </NoticeCard>
  {:else}
    <aside class="set-edit" role="status" data-testid="set-edit-banner">{@render body(false)}</aside>
  {/if}
{/if}

<style>
  /* The row: laid out in App.svelte's `trust` row, above the status bar. */
  .set-edit { display: flex; align-items: center; gap: 12px; padding: 7px 16px; border-top: 1px solid #1477C0; background: #0E2A40; color: #D8ECFA; font: 12.5px/1.4 sans-serif; }
  span { flex: 1; color: #B8D2E6; }
  .actions { display: flex; gap: 8px; flex-shrink: 0; }
  button { flex-shrink: 0; height: 26px; padding: 0 12px; border: 1px solid #3B4B57; border-radius: 4px; background: #16222A; color: #DDD; font: inherit; cursor: pointer; }
  button.primary { background: #0B5E99; border-color: #1477C0; color: #FFF; }
  /* In the card (NoticeCard lays them one above the other): the buttons at the end. */
  .stacked { flex: none; } .end { align-self: flex-end; }
</style>
