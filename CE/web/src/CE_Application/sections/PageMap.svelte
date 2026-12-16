<script>
  // The page map (Manage pages → Map): the control pages as boxes, and an arrow for every switch
  // above the pads that goes from one page to another, labelled with the switch (S1-S8). It is
  // the same thing the Controller's switch inspector sets, drawn so you can see how you get
  // around: which pages lead where, and which lead nowhere (only Page ◀ ▶ leave those).
  //
  // Drag from one page onto another to give the first a switch to the second (the first free
  // one, S1 upwards); click an arrow's label to clear that switch. Select a page to set its eight
  // switches one by one, or to copy them to every page.
  import { hostState, setSwitchPage, copySwitchesToAllPages } from '../stores/instrumentHost.js';
  import { pageSwitchEdges, sharedSwitches, freeSwitch, pageMapLayout, curvedArrow, SWITCH_COUNT } from '../screen/pageMap.js';

  let { onopen = () => {} } = $props();

  const pages = $derived($hostState.rack.pages ?? []);
  const player = $derived($hostState.player === true);
  const edges = $derived(pageSwitchEdges(pages));
  const boxes = $derived(pageMapLayout(pages.length));
  const where = $derived(new Map(pages.map((p, i) => [p.pageId, boxes.boxes[i]])));
  let selected = $state('');
  const chosen = $derived(pages.find((p) => p.pageId === selected) ?? pages[0] ?? null);
  let drag = $state(null);            // { from, x, y } while a page is being dragged to another
  let notice = $state('');
  let host = $state(null);

  const leaves = (pageId) => edges.some((e) => e.from === pageId && e.to !== pageId);
  const deadEnd = (pageId) => pages.length > 1 && !leaves(pageId);
  const here = (pageId) => edges.filter((e) => e.from === pageId && e.to === pageId).map((e) => `S${e.index}`);
  const nameOf = (pageId) => pages.find((p) => p.pageId === pageId)?.name ?? 'a page that is gone';
  const switchesOf = (page) => Array.from({ length: SWITCH_COUNT }, (_, i) => {
    const index = i + 1;
    const edge = edges.find((e) => e.from === page.pageId && e.index === index);
    const slot = page.slots?.find((s) => s.kind === 'switch' && s.index === index);
    return { index, target: edge?.to ?? '', other: !edge && ((slot?.commandSteps?.length ?? 0) > 0 || slot?.assigned) };
  });

  // A switch most pages share is a badge on the page it goes to; "Every arrow" draws them all.
  let everyArrow = $state(false);
  const grouped = $derived(everyArrow ? { shared: [], rest: edges } : sharedSwitches(pages, edges));
  const badgesOf = (pageId) => grouped.shared.filter((g) => g.to === pageId);
  const fromText = (group) => (group.from.length === pages.length ? 'every page' : `${group.from.length} pages`);
  const missing = (group) => pages.filter((p) => !group.from.includes(p.pageId)).map((p) => p.name);
  function clearShared(group) {
    for (const from of group.from) setSwitchPage(from, group.index, null);
  }

  // Both ways between two pages: the two arrows bow apart rather than lie on each other.
  const arrows = $derived(grouped.rest.filter((e) => e.to !== e.from && where.has(e.from) && where.has(e.to)).map((e) => {
    const back = edges.some((o) => o.from === e.to && o.to === e.from);
    return { ...e, ...curvedArrow(where.get(e.from), where.get(e.to), back ? 0.22 : 0.12) };
  }));

  function point(event) {
    const box = host.getBoundingClientRect();
    return { x: event.clientX - box.left + host.scrollLeft, y: event.clientY - box.top + host.scrollTop };
  }
  function begin(event, pageId) {
    if (player || event.button !== 0) return;
    selected = pageId;
    drag = { from: pageId, ...point(event), moved: false };
  }
  function move(event) {
    if (!drag) return;
    drag = { ...drag, ...point(event), moved: true };
  }
  function end(event) {
    if (!drag) return;
    const from = drag.from, moved = drag.moved;
    drag = null;
    if (!moved) return;
    const to = document.elementFromPoint(event.clientX, event.clientY)?.closest?.('[data-map-page]')?.dataset.mapPage;
    if (!to || to === from) return;
    const source = pages.find((p) => p.pageId === from);
    const existing = edges.find((e) => e.from === from && e.to === to);
    if (existing) { notice = `${source.name} already goes to ${nameOf(to)} with S${existing.index}.`; return; }
    const index = freeSwitch(source);
    if (!index) { notice = `Every switch on ${source.name} already does something: clear one first.`; return; }
    notice = '';
    setSwitchPage(from, index, pages.find((p) => p.pageId === to));
  }
</script>

<svelte:window onpointermove={move} onpointerup={end} onpointercancel={() => (drag = null)} />

<div class="page-map" data-testid="page-map">
  <p class="lead">Each arrow is a switch above the pads: a short press on the page it leaves goes to the page it points at.
    {#if !player}Drag from one page onto another to add one; click a label to clear it.{/if}
    Page ◀ ▶ still step through every page in order.
    {#if sharedSwitches(pages, edges).shared.length}A switch most pages share is a badge on the page it goes to.
      <label class="every"><input type="checkbox" bind:checked={everyArrow} data-testid="page-map-every-arrow" /> Every arrow</label>{/if}</p>
  {#if pages.length === 0}
    <p class="lead">There are no control pages yet.</p>
  {:else}
  <div class="body">
    <div class="canvas" bind:this={host}>
      <div class="plane" style={`width:${boxes.width}px;height:${boxes.height}px`}>
        <svg class="wires" width={boxes.width} height={boxes.height} aria-hidden="true">
          <defs>
            <marker id="page-map-head" viewBox="0 0 10 10" refX="9" refY="5" markerWidth="7" markerHeight="7" orient="auto-start-reverse">
              <path d="M0 0 L10 5 L0 10 Z" fill="currentColor"></path>
            </marker>
          </defs>
          {#each arrows as a (a.from + a.index)}
            <path d={a.path} marker-end="url(#page-map-head)"></path>
          {/each}
          {#if drag?.moved && where.has(drag.from)}
            {@const b = where.get(drag.from)}
            <line class="pulling" x1={b.x + b.w / 2} y1={b.y + b.h / 2} x2={drag.x} y2={drag.y}></line>
          {/if}
        </svg>
        {#each pages as page (page.pageId)}
          {@const b = where.get(page.pageId)}
          <button type="button" class="page" data-map-page={page.pageId} data-testid={`page-map-${page.pageId}`}
                  class:chosen={chosen?.pageId === page.pageId} class:dead={deadEnd(page.pageId)}
                  style={`left:${b.x}px;top:${b.y}px;width:${b.w}px;height:${b.h}px`}
                  title={deadEnd(page.pageId) ? `${page.name}: no switch leads anywhere from here, only Page ◀ ▶` : page.name}
                  onpointerdown={(e) => begin(e, page.pageId)} onclick={() => (selected = page.pageId)}
                  ondblclick={() => onopen(page.pageId)}>
            <strong>{page.name}</strong>
            <small>{deadEnd(page.pageId) ? 'no way out but ◀ ▶' : here(page.pageId).length ? `${here(page.pageId).join(' ')} lit here` : ' '}</small>
            {#if badgesOf(page.pageId).length}
              <span class="badges">
                {#each badgesOf(page.pageId) as group (group.index)}
                  <!-- svelte-ignore a11y_click_events_have_key_events, a11y_no_static_element_interactions -->
                  <span class="badge" role="button" tabindex="-1" data-testid={`page-map-shared-${page.pageId}-${group.index}`}
                        title={`S${group.index} on ${fromText(group)} goes here${missing(group).length ? ` (not on ${missing(group).join(', ')})` : ''}${player ? '' : '. Click to clear it on all of them.'}`}
                        onpointerdown={(e) => e.stopPropagation()}
                        onclick={(e) => { e.stopPropagation(); if (!player) clearShared(group); }}>S{group.index} ← {fromText(group)}</span>
                {/each}
              </span>
            {/if}
          </button>
        {/each}
        {#each arrows as a (a.from + a.index)}
          <button type="button" class="label" style={`left:${a.labelX}px;top:${a.labelY}px`}
                  data-testid={`page-map-edge-${a.from}-${a.index}`} disabled={player}
                  title={`S${a.index} on ${nameOf(a.from)} goes to ${nameOf(a.to)}${player ? '' : '. Click to clear it.'}`}
                  aria-label={`Switch S${a.index} on ${nameOf(a.from)} goes to ${nameOf(a.to)}`}
                  onclick={() => setSwitchPage(a.from, a.index, null)}>S{a.index}</button>
        {/each}
      </div>
    </div>

    {#if chosen}
      <aside class="chosen-page" data-testid="page-map-switches">
        <strong>{chosen.name}'s switches</strong>
        {#each switchesOf(chosen) as sw (sw.index)}
          <label>S{sw.index}
            <select disabled={player} value={sw.target} data-testid={`page-map-switch-${sw.index}`}
                    onchange={(e) => setSwitchPage(chosen.pageId, sw.index, pages.find((p) => p.pageId === e.currentTarget.value) ?? null)}>
              <option value="">{sw.other ? 'something else' : 'free'}</option>
              {#each pages as target (target.pageId)}
                <option value={target.pageId}>{target.name}{target.pageId === chosen.pageId ? ' (lit here)' : ''}</option>
              {/each}
            </select>
          </label>
        {/each}
        {#if !player && pages.length > 1}
          <button type="button" data-testid="page-map-copy" onclick={() => copySwitchesToAllPages(chosen.pageId)}>Copy {chosen.name}'s switches to all pages</button>
        {/if}
        {#if notice}<p class="notice" role="status">{notice}</p>{/if}
      </aside>
    {/if}
  </div>
  {/if}
</div>

<style>
  .page-map { display: flex; flex-direction: column; gap: 8px; }
  .lead { margin: 0; color: var(--host-text-soft); font-size: 12px; }
  .body { display: flex; gap: 12px; align-items: flex-start; flex-wrap: wrap; }
  .canvas { position: relative; flex: 1 1 420px; min-width: 0; overflow: auto; max-height: 460px;
            border: 1px solid var(--host-line); border-radius: 6px; background: var(--host-bg-deep, #0e1319); }
  .plane { position: relative; }
  .wires { position: absolute; inset: 0; color: var(--host-accent, #5aa9f0); pointer-events: none; }
  .wires path { fill: none; stroke: currentColor; stroke-width: 2; }
  .wires .pulling { stroke: currentColor; stroke-width: 2; stroke-dasharray: 6 5; }
  .page { position: absolute; box-sizing: border-box; display: flex; flex-direction: column; align-items: center; justify-content: center;
          gap: 2px; border: 1px solid var(--host-line); border-radius: 8px; background: var(--host-panel, #151b22);
          color: var(--host-text); cursor: grab; touch-action: none; padding: 4px; }
  .page strong { font-size: 14px; max-width: 100%; overflow: hidden; text-overflow: ellipsis; white-space: nowrap; }
  .page small { font-size: 11px; color: var(--host-text-soft); }
  .page.chosen { border: 2px solid var(--host-accent, #5aa9f0); }
  .page.dead { border-style: dashed; border-color: #ff9408; }
  .page.dead small { color: #ffb45a; }
  .badges { display: flex; flex-wrap: wrap; gap: 3px; justify-content: center; }
  .badge { font-size: 10px; font-weight: 700; padding: 0 4px; border-radius: 3px; border: 1px solid var(--host-accent, #5aa9f0);
           color: var(--host-accent, #5aa9f0); cursor: pointer; white-space: nowrap; }
  .badge:hover { text-decoration: line-through; }
  .every { margin-left: 6px; white-space: nowrap; }
  .label { position: absolute; transform: translate(-50%, -50%); font-size: 11px; font-weight: 700; padding: 1px 5px;
           border-radius: 3px; border: 1px solid var(--host-accent, #5aa9f0); background: var(--host-bg-deep, #0e1319);
           color: var(--host-accent, #5aa9f0); cursor: pointer; }
  .label:hover:not(:disabled) { text-decoration: line-through; }
  .chosen-page { flex: 0 0 220px; display: flex; flex-direction: column; gap: 4px; }
  .chosen-page label { display: grid; grid-template-columns: 28px 1fr; align-items: center; gap: 6px; }
  .notice { margin: 4px 0 0; color: #ffb45a; font-size: 12px; }
</style>
