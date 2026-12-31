<script>
  /** What the Chain tab shows: a part, the master, or a bus or a return that parts share. */
  import PluginTile from '../PluginTile.svelte';
  import { partColor } from '../../stores/instrumentHost.js';
  import { hostPartLabel, hostPartTitle } from '../../utils/hostTargetContext.js';

  let { rack, chainId = '', onchange = () => {} } = $props();
  let index = $derived(rack.parts.findIndex((p) => p.partId === chainId));
  let part = $derived(rack.parts[index] ?? null);
  let kind = $derived(chainId === 'master' ? 'master' : rack.buses.some((b) => b.busId === chainId) ? 'bus' : 'return');
</script>

<div class="picker">
  {#if part}
    <span class="tile" style={`--colour:${partColor(index)}`}><PluginTile ceId={part.pluginCeId || part.deviceProfileId || ''}
      name={part.pluginName || hostPartTitle(part)} vendor={part.pluginVendor || ''} fill /></span>
  {:else}
    <span class={`tile letter ${kind}`} aria-hidden="true">{{ master: 'M', bus: 'B', return: 'R' }[kind]}</span>
  {/if}
  <select aria-label="Showing the chain of" value={chainId} onchange={(e) => onchange(e.currentTarget.value)}>
    {#if rack.parts.length}<optgroup label="Parts">
      {#each rack.parts as p, i (p.partId)}<option value={p.partId}>{hostPartLabel(p, i)}</option>{/each}
    </optgroup>{/if}
    <optgroup label="Everything together"><option value="master">Master</option></optgroup>
    {#if rack.returns.length}<optgroup label="Returns: effects parts share">
      {#each rack.returns as r (r.returnId)}<option value={r.returnId}>{r.name}</option>{/each}
    </optgroup>{/if}
    {#if rack.buses.length}<optgroup label="Buses: groups of parts">
      {#each rack.buses as b (b.busId)}<option value={b.busId}>{b.name}</option>{/each}
    </optgroup>{/if}
  </select>
</div>

<style>
  .picker { display: flex; align-items: center; gap: 6px; }
  .tile { position: relative; width: 44px; height: 34px; flex: none; box-sizing: border-box; border-radius: 4px; overflow: hidden;
          border-left: 3px solid var(--colour, transparent); }
  .letter { display: grid; place-items: center; width: 34px; border: 0; font-size: 15px; font-weight: 700; color: #f1f4f6; }
  .master { background: #6b4f1d; } .bus { background: #2c4a66; } .return { background: #2b5a38; }
  select { height: 44px; max-width: 190px; font-size: 14px; }
</style>
