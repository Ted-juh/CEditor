<script>
  import { hostState, addModulationRoute, setModulationRoute, removeModulationRoute } from '../stores/instrumentHost.js';
  import { modulationDrag, modulationLabels } from '../stores/modulationDrag.js';
  let { targetId, parameterId, label, enabled = true, children } = $props();
  let hovered = $state(false);
  let dragging = $state(null);
  let routes = $derived($hostState.rack.modulationRoutes.filter(r => r.targetId === targetId && r.parameterId === parameterId));
  function accept(event) {
    if (!$modulationDrag || !enabled || $hostState.stageLocked) return;
    event.preventDefault();
    event.stopPropagation();
    event.dataTransfer.dropEffect = 'copy';
    hovered = true;
  }
  function drop(event) {
    if (!$modulationDrag || !enabled || $hostState.stageLocked) return;
    accept(event);
    const { sourceType, sourceId } = $modulationDrag;
    addModulationRoute({ sourceType, sourceId, sourceChannel: 0 }, targetId, parameterId, 0.25);
    hovered = false;
    modulationDrag.set(null);
  }
  function startDepth(event, route) {
    if (event.button !== 0) return;
    event.currentTarget.setPointerCapture(event.pointerId);
    dragging = { id: route.routeId, y: event.clientY, amount: route.amount };
  }
  function changeDepth(event, route) {
    if (dragging?.id !== route.routeId) return;
    const amount = Math.max(-1, Math.min(1, dragging.amount + (dragging.y - event.clientY) / 100));
    if (amount !== route.amount) setModulationRoute(route.routeId, { amount });
  }
  function arc(route) {
    const base = route.baseValue;
    const end = Math.max(0, Math.min(1, base + route.amount));
    return 'conic-gradient(from 225deg, transparent 0deg ' + Math.min(base,end)*270 + 'deg, currentColor 0deg ' + Math.max(base,end)*270 + 'deg, transparent 0deg)';
  }
</script>
<div class="target" class:eligible={enabled && !$hostState.stageLocked && $modulationDrag} role="group" aria-label={label}
  ondragover={accept} ondragleave={() => hovered = false} ondrop={drop}>
  {@render children()}
  {#if enabled && hovered && $modulationDrag}
    <small class="caption">{$modulationDrag.label} → {label}</small>
  {/if}
  {#if routes.length}
    <div class="routes">
      <span class="stack" aria-hidden="true" style:--size={16 + (routes.length - 1) * 5 + 'px'}>
        {#each routes as route, i (route.routeId)}
          <i style:width={16+i*5+'px'} style:height={16+i*5+'px'}
            style:color={'hsl(' + ((193 + i*77)%360) + ' 75% 70%)'} style:background={arc(route)}></i>
        {/each}
      </span>
      {#each routes as route, i (route.routeId)}
        <button type="button" disabled={$hostState.stageLocked} aria-label={'Depth ' + modulationLabels[route.sourceType] + ' on ' + label}
          title={'Drag vertically for depth. Double-click to remove.'}
          style:--tone={'hsl(' + ((193 + i*77)%360) + ' 75% 70%)'}
          onpointerdown={e => startDepth(e, route)} onpointermove={e => changeDepth(e, route)}
          onlostpointercapture={() => dragging = null} ondblclick={() => removeModulationRoute(route.routeId)}
          onkeydown={e => {
            if (e.key === 'Delete') removeModulationRoute(route.routeId);
            if (['ArrowUp', 'ArrowDown'].includes(e.key)) {
              e.preventDefault();
              setModulationRoute(route.routeId, { amount: Math.max(-1, Math.min(1, route.amount + (e.key === 'ArrowUp' ? .01 : -.01))) });
            }
          }}>
          <i style:background={arc(route)}></i>{modulationLabels[route.sourceType]} {Math.round(route.amount * 100)}%
        </button>
      {/each}
    </div>
  {/if}
</div>
<style>
  .target { position: relative; }
  .eligible { outline: 1px dashed #60b6c7; outline-offset: -1px; }
  .caption { position: absolute; z-index: 3; background: #142630; color: white; padding: 2px 5px; pointer-events: none; top: 0; left: 0; }
  .stack { width: var(--size); height: var(--size); position: relative; align-self: center; }
  .stack i { position: absolute; top: 50%; left: 50%; transform: translate(-50%, -50%); mask: radial-gradient(closest-side, transparent calc(100% - 2px), black calc(100% - 1px)); }
  .routes { display: flex; flex-wrap: wrap; gap: 3px; }
  .routes button { display: inline-flex; gap: 3px; align-items: center; color: var(--tone); cursor: ns-resize; touch-action: none; user-select: none; }
  i { width: 16px; height: 16px; border-radius: 50%; mask: radial-gradient(circle, transparent 44%, black 47%); }
</style>
