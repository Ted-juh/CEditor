<script>
  // Tabbed Container — the pages, and which one is showing.
  //
  // Which children belong to which page lives on the CHILDREN (Core.tabPageId), not in a list here.
  // A list would go stale the moment somebody deleted a control, and then a page would claim a
  // child that no longer exists while the child that replaced it belonged to nothing.
  import { getSection, updateControlProperty, removeControl } from '../stores/controls.js';
  import { getChildControls } from '../utils/containment.js';
  import { getControlId } from '../utils/controlOrder.js';
  import { componentListWithElement } from '../utils/componentElements.js';
  import { tabPages, childrenOnPage, moveTabPage } from '../utils/tabContainerLayout.js';
  import { availableIcons } from '../stores/appSettings.js';
  import ChevronUp from 'lucide-svelte/icons/chevron-up';
  import ChevronDown from 'lucide-svelte/icons/chevron-down';
  import GripVertical from 'lucide-svelte/icons/grip-vertical';
  import PropertyCell from '../properties/PropertyCell.svelte';
  import NumberCell from '../properties/NumberCell.svelte';
  import PropertySection from '../properties/PropertySection.svelte';
  import PropertyToggle from '../properties/PropertyToggle.svelte';
  import SwatchCluster from '../properties/SwatchCluster.svelte';
  import Layers from 'lucide-svelte/icons/layers';
  import Palette from 'lucide-svelte/icons/palette';
  import Activity from 'lucide-svelte/icons/activity';
  import FieldList from '../properties/FieldList.svelte';
  import { TAB_MOTION_FIELDS } from '../models/inspectorFieldSets.js';
  import { tabMotionOf, tabMoves } from '../utils/tabMotion.js';

  let { control = null } = $props();

  let core = $derived(getSection(control, 'Core'));
  let t = $derived(getSection(control, 'TabContainer'));
  let pages = $derived(tabPages(control));
  // The accent is the sliding bar's, the flash's and the dots' too, so it is offered whenever they are on.
  let accentShown = $derived(t?.appearance === 'instrument' || (t ? tabMoves(tabMotionOf(t)) : false));

  function set(prop, value) {
    if (!core?.id) return;
    updateControlProperty(core.id, `TabContainer.${prop}`, value);
  }
  function setPages(next) { set('pages', next); }
  function addPage() { setPages(componentListWithElement('TabContainer', 'pages', pages, t)); }
  function renamePage(index, label) {
    setPages(pages.map((page, i) => (i === index ? { ...page, label } : page)));
  }
  function setIcon(index, assetId) {
    const asset = $availableIcons.find((option) => option.value === assetId) ?? null;
    setPages(pages.map((page, i) => (i === index ? { ...page, icon: asset ? assetId : '', iconName: asset?.name ?? '' } : page)));
  }
  /**
   * Put a page somewhere else in the strip. The page that is showing stays the one showing, and
   * both writes land in one history snapshot, as a removal's do.
   */
  function movePage(from, to) {
    const next = moveTabPage(pages, t.pageIndex ?? 0, from, to);
    if (!next.moved) return;
    setPages(next.pages);
    if (next.pageIndex !== (t.pageIndex ?? 0)) set('pageIndex', next.pageIndex);
  }
  // A row being dragged by its grip, and the row it is over: dropped there, it takes that place.
  let dragging = $state(-1);
  let over = $state(-1);
  function dragStart(event, index) {
    dragging = index;
    event.dataTransfer.effectAllowed = 'move';
    event.dataTransfer.setData('text/plain', String(index));
  }
  function dragOver(event, index) {
    if (dragging < 0) return;
    event.preventDefault();
    event.dataTransfer.dropEffect = 'move';
    over = index;
  }
  function drop(event, index) {
    if (dragging < 0) return;
    event.preventDefault();
    movePage(dragging, index);
    dragging = -1; over = -1;
  }

  // The page whose removal is waiting on an answer: it has controls on it, and whether they move
  // or go with it is the author's to say. An empty page is removed without asking.
  let asking = $state(null);
  let askingPage = $derived(asking == null ? null : pages.find((page) => String(page.id) === asking) ?? null);
  let askingCount = $derived(askingPage ? onPage(askingPage).length : 0);
  let landingLabel = $derived.by(() => {
    const first = pages.find((page) => String(page.id) !== asking);
    return first?.label ?? 'the first page';
  });

  function onPage(page) { return childrenOnPage(control, page?.id, getChildControls(control)); }

  function removePage(index) {
    // Never down to zero: with no pages at all there is nowhere for a control to be, and nothing
    // on screen to add a page with.
    if (pages.length <= 1) return;
    if (onPage(pages[index]).length) { asking = String(pages[index].id); return; }
    dropPage(index);
  }
  /**
   * Take the page out. Its controls either stay, and childPageId puts them on the first page that
   * is left, or are removed with it. Both writes land inside one history snapshot, so one Undo
   * brings the page back with everything that was on it.
   */
  function dropPage(index, { withControls = false } = {}) {
    const page = pages[index];
    if (!page || pages.length <= 1) return;
    const next = [...pages];
    next.splice(index, 1);
    const showing = t.pageIndex ?? 0;
    if (withControls) for (const child of onPage(page)) removeControl(getControlId(child));
    setPages(next);
    // Keep the page that was showing on screen where it survives, and stay inside the list.
    const stay = showing > index ? showing - 1 : showing;
    if (stay !== showing || stay >= next.length) set('pageIndex', Math.min(stay, next.length - 1));
    asking = null;
  }
  function answer(withControls) {
    const index = pages.findIndex((page) => String(page.id) === asking);
    if (index < 0) { asking = null; return; }
    dropPage(index, { withControls });
  }
</script>

{#if t}
  <PropertySection title="Pages" icon={Layers}>
    {#snippet tools()}
      <button type="button" class="hdr-btn" title="Add page" onclick={addPage}>+ Add</button>
    {/snippet}
    <PropertyCell label="" span={4} hint="A control belongs to whichever page was showing when it was dropped in. Drag a page by its grip, or use the arrows, to change the order of the tabs: its controls go with it. Removing a page that has controls on it asks whether they move to the first page or are deleted with it." compact>
      <div class="pages" role="list">
        {#each pages as page, index (page.id ?? index)}
          <div class="page-row" class:active={(t.pageIndex ?? 0) === index} class:over={over === index && dragging !== index}
            data-tab-page={index} role="listitem"
            ondragover={(event) => dragOver(event, index)} ondrop={(event) => drop(event, index)}>
            <span class="grip" title="Drag to reorder" aria-hidden="true" draggable="true"
              ondragstart={(event) => dragStart(event, index)} ondragend={() => { dragging = -1; over = -1; }}><GripVertical size={12} /></span>
            <button type="button" class="show" title="Show this page" onclick={() => set('pageIndex', index)}>
              {(t.pageIndex ?? 0) === index ? '●' : '○'}
            </button>
            <input
              class="val name" type="text" value={page.label ?? `Page ${index + 1}`}
              onchange={(event) => renamePage(index, event.target.value)}
            />
            <select class="val icon-pick" aria-label="Tab icon" title="An icon on the tab, left of its name. A tab too narrow for both shows the icon alone."
              value={page.icon ?? ''} onchange={(event) => setIcon(index, event.target.value)}>
              <option value="">No icon</option>
              {#each $availableIcons as option}
                <option value={option.value}>{option.label}</option>
              {/each}
            </select>
            <button type="button" class="move" title="Move earlier" aria-label="Move page earlier" disabled={index === 0}
              onclick={() => movePage(index, index - 1)}><ChevronUp size={12} /></button>
            <button type="button" class="move" title="Move later" aria-label="Move page later" disabled={index === pages.length - 1}
              onclick={() => movePage(index, index + 1)}><ChevronDown size={12} /></button>
            <button type="button" class="remove" title="Remove" disabled={pages.length <= 1} onclick={() => removePage(index)}>×</button>
          </div>
          {#if asking === String(page.id)}
            <div class="ask" role="group" aria-label="Controls on this page">
              <span class="ask-text">{askingCount} {askingCount === 1 ? 'control is' : 'controls are'} on this page.</span>
              <button type="button" class="ask-btn" onclick={() => answer(false)}>Move to {landingLabel}</button>
              <button type="button" class="ask-btn danger" onclick={() => answer(true)}>Delete {askingCount === 1 ? 'it' : 'them'}</button>
              <button type="button" class="ask-btn" onclick={() => { asking = null; }}>Cancel</button>
            </div>
          {/if}
        {/each}
      </div>
    </PropertyCell>

    <PropertyCell label="Tab strip" span={2} hint="Off leaves the pages switchable only by binding or script — which is what a footswitch-driven page set wants.">
      <PropertyToggle value={t.showStrip !== false} onchange={(next) => set('showStrip', next)} />
    </PropertyCell>
    <PropertyCell label="Edge" span={2} hint="Which side the strip sits on.">
      <select class="val" value={t.edge ?? 'top'} onchange={(event) => set('edge', event.target.value)}>
        <option value="top">Top</option>
        <option value="bottom">Bottom</option>
        <option value="left">Left</option>
        <option value="right">Right</option>
      </select>
    </PropertyCell>
    <NumberCell label="Strip size" min={12} max={80} step={1} value={t.stripSize ?? 26} onchange={(v) => set('stripSize', v)} />
  </PropertySection>

  <PropertySection title="Colours" icon={Palette}>
    <PropertyCell label="Style" span={4}>
      <select class="val" value={t.appearance ?? 'flat'} onchange={(event) => set('appearance', event.target.value)}>
        <option value="flat">Flat</option>
        <option value="instrument">Instrument</option>
      </select>
    </PropertyCell>
    <PropertyCell label="" span={4} compact>
      <SwatchCluster swatches={[
        { key: 'stripColour', label: 'Strip', value: t.stripColour ?? 'FF1B1B20', target: { type: 'control', controlId: core?.id, path: 'TabContainer.stripColour' } },
        { key: 'tabColour', label: 'Tab', value: t.tabColour ?? 'FF26262E', target: { type: 'control', controlId: core?.id, path: 'TabContainer.tabColour' } },
        { key: 'activeTabColour', label: 'Active', value: t.activeTabColour ?? 'FF3A5A80', target: { type: 'control', controlId: core?.id, path: 'TabContainer.activeTabColour' } },
        { key: 'labelColour', label: 'Label', value: t.labelColour ?? 'FFB9B9B9', target: { type: 'control', controlId: core?.id, path: 'TabContainer.labelColour' } },
        { key: 'activeLabelColour', label: 'Active label', value: t.activeLabelColour ?? 'FFFFFFFF', target: { type: 'control', controlId: core?.id, path: 'TabContainer.activeLabelColour' } },
        ...(accentShown ? [{ key: 'accentColour', label: 'Accent', value: t.accentColour ?? 'FFE2A52C', target: { type: 'control', controlId: core?.id, path: 'TabContainer.accentColour' } }] : []),
      ]} />
    </PropertyCell>
  </PropertySection>

  <!-- Drawn in Preview and the player only (utils/tabMotion.js); the Demo's pages are drawn, never sent. -->
  <PropertySection title="Motion" icon={Activity}>
    <FieldList fields={TAB_MOTION_FIELDS} values={t} set={(prop, value) => set(prop, value)} />
  </PropertySection>
{/if}

<style>
  .pages { display: flex; flex-direction: column; gap: 4px; }
  .page-row { display: flex; align-items: center; gap: 4px; }
  .page-row .name { flex: 1; min-width: 0; }
  .page-row.over { outline: 1px dashed #5B9BD5; outline-offset: 1px; }
  .grip { display: inline-flex; align-items: center; color: #777; cursor: grab; }
  .page-row .icon-pick { flex: 0 1 84px; min-width: 0; }
  .move { display: inline-flex; align-items: center; }
  .move:disabled { opacity: 0.35; cursor: default; }
  .show, .remove, .move {
    background: #262630; border: 1px solid #3A3A44; border-radius: 3px; color: #999;
    font-family: inherit; font-size: 11px; padding: 2px 7px; cursor: pointer;
  }
  .page-row.active .show { color: #5B9BD5; border-color: #3A5A80; }
  .remove:hover:not(:disabled) { color: #E57373; }
  .ask { display: flex; flex-wrap: wrap; align-items: center; gap: 4px; padding: 4px 6px; margin: 0 0 2px 22px;
    border-left: 2px solid #E5A54B; background: rgba(229, 165, 75, 0.08); font-size: 11px; }
  .ask-text { flex: 1 1 100%; opacity: 0.85; }
  .ask-btn { padding: 2px 8px; border: 1px solid rgba(255, 255, 255, 0.18); border-radius: 3px;
    background: transparent; color: inherit; font: inherit; cursor: pointer; }
  .ask-btn:hover { background: rgba(255, 255, 255, 0.08); }
  .ask-btn.danger { border-color: rgba(229, 115, 115, 0.6); color: #E57373; }
  .remove:disabled { opacity: 0.35; cursor: default; }
</style>
